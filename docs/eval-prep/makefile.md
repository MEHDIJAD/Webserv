# Makefile — Questions & Answers

Questions asked while reading the Makefile line by line.

## Table of Contents

- [What do -MMD and -MP mean?](#what-do--mmd-and--mp-mean)
- [Do we need .d files to prevent relinking?](#do-we-need-d-files-to-prevent-relinking)
- [The HEADERS variable approach — older simpler fix](#the-headers-variable-approach--older-simpler-fix)
- [Is -MMD -MP forbidden in 42 projects?](#is-it-forbidden-in-42-projects)

---

## What do `-MMD` and `-MP` mean?

```makefile
%.o: %.cpp
    $(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@
```

They are dependency tracking flags — they tell the compiler to generate `.d` files automatically while compiling.

**`-MMD` — generate a dependency file:**

While compiling `HttpParser.cpp` into `HttpParser.o`, also write `HttpParser.d` containing:
```makefile
src/parser/HttpParser.o: src/parser/HttpParser.cpp \
  include/HttpParser.hpp \
  include/WebservContracts.hpp \
  include/const.hpp \
  include/utils.hpp
```

This tells Make: "`HttpParser.o` depends on these header files too — not just the `.cpp`."
Without this, if you change `const.hpp`, Make has no idea `HttpParser.o` needs recompiling. It skips it and you get a stale build.

**`-MP` — add phony targets for headers:**

Adds an empty rule for each header in the `.d` file:
```makefile
include/const.hpp:
include/utils.hpp:
```

Without `-MP`: if you delete or rename a header, Make reads the old `.d` file, sees the missing header as a dependency, and crashes:
```
No rule to make target 'include/old_header.hpp'
```
With `-MP`: Make sees the empty rule, ignores it, and continues cleanly.

**Why `-MMD` and not `-MD`:**

`-MD` also tracks system headers (`<iostream>`, `<string>`, etc.). That is overkill — system headers never change. `-MMD` only tracks **your own headers** — same practical benefit, smaller `.d` files.

**The full picture:**
```
compile HttpParser.cpp
    → produces HttpParser.o        (object file)
    → produces HttpParser.d        (dependency rules) ← bonus from -MMD -MP

then: -include $(DEPS)
    → Makefile reads all .d files
    → now knows about header dependencies
    → next make: change const.hpp → recompiles everything that included it
```

---

## Do we need `.d` files to prevent relinking?

No — `.d` files prevent **missing recompilation**, not relinking. There is a difference.

**Without `.d` files — the problem:**

You change `const.hpp`. Make looks at its rule:
```makefile
HttpParser.o: HttpParser.cpp
```
It asks: "is `HttpParser.o` newer than `HttpParser.cpp`?" → YES → skip.
It has no idea `const.hpp` changed. `HttpParser.o` is stale but Make does not know. Your change has no effect.

**With `.d` files — the fix:**

The `.d` file says:
```makefile
HttpParser.o: HttpParser.cpp include/const.hpp include/utils.hpp ...
```
Now Make asks: "is `HttpParser.o` newer than ALL of those?" → `const.hpp` changed → NO → recompile.

**Relinking is a separate thing — already handled automatically:**
```
header changed → .d triggers recompilation → new .o → .o newer than binary → relink
```

The `.d` files handle the first step. The rest follows from existing Makefile rules.

---

## The HEADERS variable approach — older simpler fix

The older simpler approach that also works:

```makefile
HEADERS = include/const.hpp include/utils.hpp include/WebservContracts.hpp

%.o: %.cpp $(HEADERS)
    $(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@
```

Every `.o` depends on ALL headers. If ANY header changes → ALL `.o` files recompile.

**It works. But it is a blunt instrument.**

Change one line in `const.hpp` → all 8 `.cpp` files recompile even if only 2 of them actually include it.

With `.d` files, Make knows the exact dependency graph:
```
const.hpp changed → only recompile files that actually include it
                  → NOT files that never included it
```

**Comparison:**

| Approach | How it works | Downside |
|---|---|---|
| `HEADERS` variable | all `.o` depend on all headers | one header change = full recompile |
| `-MMD -MP` `.d` files | each `.o` knows exactly which headers it needs | slightly more complex Makefile |

For a project with 8 files — zero practical difference. A full recompile takes ~3 seconds either way. The `-MMD -MP` approach is what professional projects use when hundreds of files make a full recompile take minutes.

---

## Is it forbidden in 42 projects?

No — neither approach is forbidden. The 42 subject only requires these 4 rules exist and work correctly:

```
make        → builds the project
make clean  → removes object files
make fclean → removes object files + binary
make re     → full rebuild
```

And one strict check:
```
make → build
make → "nothing to do"   ← no recompilation when nothing changed
```

Both the `HEADERS` variable approach and the `-MMD -MP` approach pass this check. The evaluator does not care which you use — as long as the 4 targets work and unnecessary recompilation does not happen.
