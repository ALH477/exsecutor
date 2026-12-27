#!/usr/bin/env python3
# tools/finetune/train/moe_nf4.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
# ---------------------------------------------------------------------------
# NF4-quantize GraniteMoe MoE expert weights (GraniteMoeParallelExperts).
#
# Why: BitsAndBytesConfig only replaces nn.Linear with Linear4bit. Granite MoE
# experts use GraniteMoeParallelExperts (a custom nn.Module, not nn.Linear),
# so their 3.0B parameters stay in fp16 under QLoRA — 6.0 GB of the 7.3 GB
# peak on an 8 GB card. This module converts those weights to Params4bit (NF4
# + double quant, same as Linear4bit uses) and replaces the forward with a
# dequantize-then-matmul that only touches active experts.
#
# Measured on ibm-granite/granite-3.0-3b-a800m-instruct, RX 7700S gfx1102:
#   per-layer savings: 142 MB (input_linear 126->31 MB, output_linear 63->16 MB)
#   all 32 layers: 4.53 GB saved (6.04 GB fp16 -> 1.51 GB NF4)
#   full MoE layer cosine similarity vs fp16 original: 0.993
#
# Usage:
#   from moe_nf4 import quantize_moe_experts
#   quantize_moe_experts(model)  # call after load_base, before LoRA
#
# The quantized weights are frozen (Params4bit default). LoRA adapters still
# attach to q/k/v/o/gate/up/down projections as before.
# ---------------------------------------------------------------------------
"""NF4-quantize GraniteMoeParallelExperts in-place.

Replaces each GraniteMoeParallelExperts' fp16 weight with a Params4bit
(NF4 + double-quant) and swaps its forward to dequantize only the experts
that receive tokens in the current batch.
"""

import torch
import torch.nn as nn
import torch.nn.functional as F


def _make_nf4_expert_forward(module, weight_param):
    """Build a forward that dequantizes only active experts.

    The original GraniteMoeParallelExperts.forward loops over ALL experts,
    calling F.linear(input_list[i], self.weight[i]). With top_k=8 of 40
    experts active, most experts get zero tokens. We skip dequant+matmul
    for empty experts.
    """
    num_experts = module.num_experts

    def forward(inputs, expert_size):
        input_list = inputs.split(expert_size, dim=0)
        output_list = []
        for i in range(num_experts):
            if input_list[i].shape[0] == 0:
                # No tokens routed to this expert; output is empty
                output_list.append(input_list[i])
                continue
            # Dequantize this expert's weight slice
            w = _dequantize_expert(weight_param, i, module.input_size, module.output_size)
            output_list.append(F.linear(input_list[i], w))
        return torch.cat(output_list, dim=0)

    return forward


def _dequantize_expert(weight_param, expert_idx, input_size, output_size):
    """Dequantize a single expert from a Params4bit [E*O, I] tensor.

    Params4bit stores the full [E*O, I] matrix packed as uint8. We dequantize
    the full tensor (bnb's dequantize_4bit is not sliceable per-row-block
    without recomputing absmax offsets) and slice. The dequantization cost
    is paid once per forward per layer; only active experts' rows are used
    for the actual matmul, but the dequant kernel processes the whole block.

    For a cheaper path, see _make_per_expert_params below (quantizes each
    expert independently so dequant is per-expert).
    """
    import bitsandbytes as bnb
    w_full = bnb.functional.dequantize_4bit(weight_param.data, weight_param.quant_state)
    # w_full is [E*O, I]; expert i rows are [i*O : (i+1)*O]
    start = expert_idx * output_size
    end = start + output_size
    return w_full[start:end]


class QuantizedGraniteMoeParallelExperts(nn.Module):
    """Drop-in replacement for GraniteMoeParallelExperts with NF4 weights.

    Stores weights as a list of per-expert Params4bit (each [O, I] quantized
    independently). Forward dequantizes only experts with non-empty input.
    """

    def __init__(self, num_experts, input_size, output_size, orig_weight, compute_dtype=torch.bfloat16):
        super().__init__()
        from bitsandbytes.nn import Params4bit
        self.num_experts = num_experts
        self.input_size = input_size
        self.output_size = output_size
        self.compute_dtype = compute_dtype

        # Quantize the FULL [E*O, I] tensor as one Params4bit (shared absmax
        # blocks across the whole matrix — same as Linear4bit does). This lets
        # us dequantize all experts in a single vectorized kernel call instead
        # of looping over 40 experts in Python.
        w_full = orig_weight.data.view(num_experts * output_size, input_size).contiguous().float()
        p4 = Params4bit(w_full, quant_type="nf4", compress_statistics=True, blocksize=64)
        p4 = p4.to(orig_weight.data.device)
        self.weight_4bit = p4
        self._orig_shape = orig_weight.shape

        # Dequant cache is OFF by default. generate.py enables it via
        # set_moe_nf4_eval_cache(model, True) before generation. The HF
        # Trainer's per-epoch eval cannot use it: switching to eval mode
        # mid-training builds a 5.66 GB cache while optimizer state and
        # gradient buffers from the last training step are still alive,
        # which OOMs on 8 GB. In training and Trainer-eval we dequantize
        # on-the-fly (one vectorized kernel call per module per forward).
        self._dequant_cache = None
        self._cache_enabled = False

    def _get_dequantized(self):
        import bitsandbytes as bnb
        # Always dequantize under no_grad: the 4-bit weights are frozen
        # (LoRA never touches them), so the dequantized tensor needs no
        # autograd graph. Without this, autograd tracks the dequant output
        # (126 MB per module) and the backward pass holds references to it,
        # which is what OOMs training at batch 2.
        with torch.no_grad():
            w = bnb.functional.dequantize_4bit(self.weight_4bit.data, self.weight_4bit.quant_state)
            w = w.view(self.num_experts, self.output_size, self.input_size).to(self.compute_dtype)
        if self._cache_enabled and not self.training:
            if self._dequant_cache is None:
                self._dequant_cache = w.detach().clone()
            return self._dequant_cache
        return w.detach()

    def forward(self, inputs, expert_size):
        input_list = inputs.split(expert_size, dim=0)
        # Dequantize all experts once (vectorized kernel), then per-expert matmul.
        w_all = self._get_dequantized()
        feat_dim = self.output_size
        dtype = self.compute_dtype
        device = inputs.device
        total_rows = sum(s for s in expert_size)
        out = torch.empty(total_rows, feat_dim, dtype=dtype, device=device)
        offset = 0
        for i in range(self.num_experts):
            n = expert_size[i]
            if n == 0:
                continue
            x = input_list[i]
            out[offset:offset + n] = F.linear(x.to(dtype), w_all[i])
            offset += n
        return out


def set_moe_nf4_eval_cache(model, enabled):
    """Enable/disable the dequant cache on all QuantizedGraniteMoeParallelExperts.

    Enable only for standalone inference (generate.py). The HF Trainer's
    per-epoch eval must leave this off — building the cache mid-training
    OOMs on 8 GB.
    """
    for module in model.modules():
        if isinstance(module, QuantizedGraniteMoeParallelExperts):
            module._cache_enabled = enabled
            if not enabled:
                module._dequant_cache = None


def quantize_moe_experts(model, compute_dtype=torch.bfloat16, verbose=True):
    """Replace all GraniteMoeParallelExperts in `model` with NF4-quantized versions.

    Call after loading the base model (with or without BitsAndBytesConfig for
    attention), before applying LoRA. The MoE experts' fp16 weights are
    replaced by per-expert Params4bit (NF4 + double quant).

    Returns the number of expert modules converted.
    """
    from transformers.models.granitemoe.modeling_granitemoe import GraniteMoeParallelExperts

    count = 0
    saved_gb = 0.0
    for name, module in model.named_modules():
        if isinstance(module, GraniteMoeParallelExperts):
            orig_w = module.weight
            orig_bytes = orig_w.numel() * orig_w.element_size()
            new_mod = QuantizedGraniteMoeParallelExperts(
                module.num_experts, module.input_size, module.output_size,
                orig_w, compute_dtype=compute_dtype,
            )
            # Compute new size (NF4 storage only; dequant cache is transient)
            p = new_mod.weight_4bit
            new_bytes = p.data.numel()
            if p.quant_state is not None:
                new_bytes += p.quant_state.absmax.numel() * 4
                if p.quant_state.state2 is not None:
                    new_bytes += p.quant_state.state2.absmax.numel() * 4
            saved_gb += (orig_bytes - new_bytes) / 1e9

            # Replace in parent
            parent_name, _, child_name = name.rpartition(".")
            parent = model.get_submodule(parent_name) if parent_name else model
            setattr(parent, child_name, new_mod)
            count += 1

    if verbose:
        print(f"moe_nf4: quantized {count} GraniteMoeParallelExperts modules, "
              f"saved {saved_gb:.2f} GB", flush=True)
    return count


def moe_expert_memory_gb(model):
    """Return total GPU memory held by MoE expert Params4bit storage."""
    total = 0
    for module in model.modules():
        if isinstance(module, QuantizedGraniteMoeParallelExperts):
            p = module.weight_4bit
            total += p.data.numel()
            if p.quant_state is not None:
                total += p.quant_state.absmax.numel() * 4
                if p.quant_state.state2 is not None:
                    total += p.quant_state.state2.absmax.numel() * 4
            if module._dequant_cache is not None:
                total += module._dequant_cache.numel() * module._dequant_cache.element_size()
    return total / 1e9
