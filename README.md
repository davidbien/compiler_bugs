# compiler_bugs

Small programs that reproduce compiler bugs. Each program stands alone: it uses only the standard library, so it
can be sent to a compiler's vendor as it is.

## Layout

One directory per bug, under the compiler it is found in:

```
<compiler>/<short-name>/
  README.md     what the standard says, what the compiler does, the versions and flags tried, how to build and run
  *.cpp         the reproducer: it prints what it sees and exits non-zero when the bug shows
```

Each README says:
- **Expected**: what the C++ standard requires, with its clause.
- **Actual**: what the compiler does instead.
- **Tried**: the compiler versions and flags that show it, and the ones that do not.
- **Build and run**: the exact command line.
- **Reported**: where and when it was reported, if it has been.

## Bugs

| Directory | Compiler | Summary | Reported |
| --- | --- | --- | --- |
| `msvc/static-aggregate-brace-init-throw/` | MSVC 19.16 - 19.52 | A function-local static of aggregate type, aggregate-initialised ( `T s{}`, `T s = { ... }`, ... ), whose initialisation throws is never retried: the next call hangs | [Developer Community 11192754](https://developercommunity.visualstudio.com/t/MSVC-C-function-local-aggregate-static/11192754), 9 Dec 2026 |
