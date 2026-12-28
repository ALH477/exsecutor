<!--
tools/exslsp-README.md
SPDX-License-Identifier: GPL-3.0-or-later
Copyright (C) 2026 DeMoD LLC.
-->
# exslsp — Exsecutor language server

`tools/exslsp.py` is a Language Server Protocol server for `.exsc` files. It
uses only the Python 3 standard library, talks JSON-RPC 2.0 with
`Content-Length` framing over stdio, and does not change `exsc`.

## Running

```sh
make                                   # builds build/exsc
python3 tools/exslsp.py                # speaks LSP on stdin/stdout
python3 tools/exslsp.py --exsc /path/to/exsc --hospes x86_64-linux
```

How the compiler is found, in order:

1. `--exsc PATH`
2. the `EXSC` environment variable
3. `build/exsc` under a workspace folder the client reports, then next to
   `tools/`, then under the current directory
4. `exsc` on `PATH`

A `--exsc` or `EXSC` path that does not exist is reported, not silently
replaced by another binary. `--hospes` is the target triple passed to
`exsc aedifica` (default `x86_64-linux`; `exsc` requires one). A client may
also pass `initializationOptions: {"exsc": ..., "hospes": ...}`.

## Capabilities

| LSP method | behaviour |
|---|---|
| `initialize` / `initialized` / `shutdown` / `exit` | lifecycle; negotiates `utf-8` positions if the client offers them, otherwise `utf-16` |
| `textDocument/didOpen`, `didChange` (full or ranged), `didSave`, `didClose` | keep the buffer; publish diagnostics after open, change and save, and clear them on close |
| `textDocument/publishDiagnostics` | runs `exsc aedifica --hospes TRIPLE --diagnostica json FILE` with no `-o`, so only the front end and checker run. Real `EXS-E####` codes, messages, notes and suggestions; ranges come from the compiler's byte spans, converted to the client's encoding. If `exsc` cannot be found, a warning says so and legacy `Mundus` identifiers are flagged (use `Christus`). |
| `textDocument/documentSymbol` | `functio`, `structura`, `typus`, `interfacies`, `potestas`, `externus` blocks and top-level `firma` / `mutabilis` bindings; parameters, struct fields, sum `casus` and members of `interfacies` / `externus` as children when the client supports hierarchical symbols |
| `textDocument/hover` | the 31 reserved words (spec §8.4), contextual operator words, the 13 capability atoms, primitive and bit-width types, prelude types, and declarations in the current document (their signature) |
| `textDocument/definition` | same-file definition of a declared name under the cursor |
| `textDocument/completion` | keywords, capability atoms, primitive types, prelude types, contextual words, and names declared in the current document |

Limits: each document is checked on its own. `exsc` compiles the files named
on its command line as one unit (spec §12), so a file that calls functions
defined in a sibling file shows `EXS-E0301` for those names, as it would when
compiled alone. Definition and symbols do not cross files.

## Editor setup

Replace `/path/to/exsecutor` with your checkout.

### Neovim (nvim-lspconfig, or the built-in `vim.lsp` on 0.11+)

```lua
vim.filetype.add({ extension = { exsc = "exsecutor" } })
vim.lsp.config("exslsp", {
  cmd = { "python3", "/path/to/exsecutor/tools/exslsp.py" },
  filetypes = { "exsecutor" },
  root_markers = { ".git" },
})
vim.lsp.enable("exslsp")
```

### Helix (`languages.toml`)

```toml
[language-server.exslsp]
command = "python3"
args = ["/path/to/exsecutor/tools/exslsp.py"]

[[language]]
name = "exsecutor"
scope = "source.exsecutor"
file-types = ["exsc"]
comment-token = "//"
language-servers = ["exslsp"]
```

### Emacs (eglot)

```elisp
(define-derived-mode exsecutor-mode prog-mode "Exsecutor"
  (setq-local comment-start "// "))
(add-to-list 'auto-mode-alist '("\\.exsc\\'" . exsecutor-mode))
(with-eval-after-load 'eglot
  (add-to-list 'eglot-server-programs
               '(exsecutor-mode . ("python3" "/path/to/exsecutor/tools/exslsp.py"))))
```

### VS Code (generic LSP client)

VS Code has no built-in generic client; any generic LSP extension works. With
one that reads a server table, the entry looks like:

```json
{
  "exslsp": {
    "command": "python3",
    "args": ["/path/to/exsecutor/tools/exslsp.py"],
    "filetypes": ["exsecutor"]
  }
}
```

plus a `files.associations` entry mapping `*.exsc` to the `exsecutor`
language id.

## Tests

```sh
python3 -m unittest discover -s tools -p 'test_exslsp.py' -v
```
