# Sinter for Visual Studio Code
A Visual Studio Code extension providing syntax highlighting, code snippets, IntelliSense, and execution support for the **Sinter** programming language.

![Version](https://img.shields.io/badge/Version-27.03-blue)
![License](https://img.shields.io/badge/License-MIT-green)

## About Sinter
Sinter is a programming language built for speed, power, simplicity, clarity, readability, and modernity. It's under the MIT License. Created by one person.

This extension adds support for the Sinter language to VS Code.

## Features
### Syntax Highlighting
Full syntax highlighting for:

- **Keywords**: `function`, `if`, `else`, `for`, `in`, `import`, `as`, `constant`, `and`, `or`, `match`, `case`, `break`, `continue`, `return`, `async`, `await`.
- **Literals**: Numbers (including scientific notation), strings, booleans (`true`, `false`), `none`.
- **Comments**: Line comments (`//`).
- **Operators**: Arithmetic (`+`, `-`, `*`, `/`, `%`), Comparison (`==`, `!=`, `<`, `>`, `<=`, `>=`), Logical (`and`, `or`).
- **Structures**: Function definitions, table literals `[]`, string interpolation `"{}"`.

### Advanced IntelliSense & Autocompletion
Smart suggestions for:

- **Keywords**: Control flow and logical operators.
- **16 Standard Libraries**: `os`, `sys`, `math`, `string`, `table`, `random`, `json`, `xml`, `csv`, `base`, `regex`, `crypto`, `zip`, `datetime`, `network`, `ui`.
- **Library Functions**: Auto-complete for hundreds of functions like `os.read()`, `sys.platform`, `random.integer()`, `json.encode()`, etc.

### Problems Panel
Syntax and semantic errors are reported in the **Problems** panel while you type. The checks use the real Sinter tokenizer and parser, compiled to WebAssembly, so the errors match what the `sinter` command reports.

- Syntax errors, such as `x = = 3`.
- Undefined variables and functions, unknown library functions, and wrong argument counts.
- Misplaced `return`, `break`, and `continue`.
- Indentation and string escape errors.

Building the language server needs `clang` with the `wasm32-wasi` target and `wasi-libc` (see `source/lsp/build_wasm.sh`). Run `npm run build:wasm` in this folder before packaging.

### Run Code
Execute your current Sinter file directly from VS Code:

- **Command Palette**: `Sinter: Run Current File`
- **Keyboard Shortcut**: `F5` (when editing an `.sinter` file)
- **Terminal**: Runs the file in a dedicated "Sinter" terminal instance.

### Language Configuration
- **Auto-closing**: Supports automatic closing of parentheses `()`, brackets `[]`, and quotes `""` & `''`.
- **Indentation Rules**: Smart indentation for blocks following `function`, `if`, `else if`, `else`, and `for`.

## Installation
1. Install the [Sinter Interpreter](https://github.com/is-nobody/sinter-language/releases) on your system.
   - Ensure the `sinter` command is available in your system's PATH.
2. Install this extension from the VS Code Marketplace or by installing the `.vsix` file.
3. Open any file with the `.sinter` extension.