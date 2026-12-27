# Tests

From the project root, in an ESP-IDF shell:

```sh
python -m pip install -r tests/requirements.txt    # once
python -m pytest tests
```

| Folder | What it covers | Needs |
|---|---|---|
| `unit/` | plain logic and source files, on your PC | `g++` |

A test is skipped, with the reason shown, when a tool it needs is missing.
