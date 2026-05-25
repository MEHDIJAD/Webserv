# Makefile — Full Explanation

For team presentation. Format: logic → abstraction → line by line.

---

## Logic — What is the job of the Makefile?

A Makefile is a **build automation script**. Instead of typing the full compiler
command every time you change a file, you type `make` and it figures out:

1. Which files changed since the last build
2. Only recompile the files that actually changed
3. Link everything together into the final binary

Without a Makefile you would need to run something like this manually every time:
```bash
c++ -Wall -Wextra -Werror -std=c++98 -I./include main.cpp src/config/ConfigParser.cpp ... -o webserv
```

With the Makefile: just `make`.

---

## Abstraction — The big picture

```
Source files (.cpp)
      ↓  compile each one separately
Object files (.o)   ← recompiled only if the .cpp or its headers changed
      ↓  link all together
Final binary (webserv)
```

The Makefile has 5 targets:

| Target | What it does |
|---|---|
| `all` | build the binary (default) |
| `clean` | delete .o and .d files |
| `fclean` | clean + delete the binary |
| `re` | fclean + all (full rebuild) |
| `%.o` | pattern rule — how to compile one .cpp into one .o |

---

## Line by Line

```makefile
NAME     := webserv
CXX      := c++
CXXFLAGS := -Wall -Wextra -Werror -std=c++98
INCLUDES := -I./include
```

**Variables** — defined once, used everywhere. `:=` means immediate assignment.

- `NAME` — the output binary name
- `CXX` — the compiler to use (`c++` is the system C++ compiler, usually g++)
- `CXXFLAGS` — compiler flags applied to every compilation:
  - `-Wall` → enable all common warnings
  - `-Wextra` → enable extra warnings beyond -Wall
  - `-Werror` → treat every warning as an error — code must be warning-free to compile
  - `-std=c++98` → enforce C++98 standard — no C++11/14/17 features allowed
- `INCLUDES` → tell the compiler where to find header files (`-I./include` means look in `./include/`)

---

```makefile
SRCS :=  main.cpp \
         src/config/ConfigParser.cpp \
         src/server/Server.cpp \
         src/parser/HttpParser.cpp \
         src/router/Router.cpp \
         src/executor/Executor.cpp \
         src/response/ResponseBuilder.cpp \
         src/cgi/CGI.cpp
```

`SRCS` — the list of all `.cpp` source files. The `\` at the end of each line is a
**line continuation** — tells make the list continues on the next line.
This is purely cosmetic — same as writing them all on one line.

---

```makefile
OBJS := $(SRCS:.cpp=.o)
DEPS := $(SRCS:.cpp=.d)
```

**Pattern substitution** — two of the most useful Makefile tricks.

`$(SRCS:.cpp=.o)` means: take the `SRCS` list and replace every `.cpp` with `.o`.

Result:
```
main.o  src/config/ConfigParser.o  src/server/Server.o  ...
```

`$(SRCS:.cpp=.d)` does the same but produces `.d` files (dependency files — explained below).

You never manually maintain the `OBJS` or `DEPS` lists — they are derived automatically from `SRCS`. Add a new `.cpp` to `SRCS` and everything updates.

---

```makefile
all: $(NAME)
```

`all` is the **default target** — the one that runs when you just type `make`.
It depends on `$(NAME)` (which is `webserv`). Make looks at whether `webserv`
exists and is up to date, then decides what to do.

---

```makefile
$(NAME): $(OBJS)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(OBJS) -o $(NAME)
	@echo "\033[1;32m[BUILD]\033[0m $(NAME) ready"
```

This is the **link step**. When all `.o` files are ready, link them into the binary.

- `$(NAME): $(OBJS)` → `webserv` depends on all `.o` files — if any `.o` is newer
  than `webserv`, re-link
- `$(CXX) ... $(OBJS) -o $(NAME)` → the actual linker command:
  `c++ -Wall -Wextra -Werror -std=c++98 -I./include main.o ... -o webserv`
- `@echo "..."` → print a green `[BUILD] webserv ready` message. The `@` prefix
  suppresses echoing the command itself — only the output is shown.
- `\033[1;32m` → ANSI escape code for bold green. `\033[0m` resets to default color.

**Important:** the indentation before the commands MUST be a **TAB character**, not spaces.
Make requires tabs. Spaces cause a cryptic error: `missing separator`.

---

```makefile
%.o: %.cpp
	$(CXX) $(CXXFLAGS) $(INCLUDES) -MMD -MP -c $< -o $@
```

This is a **pattern rule** — it tells make how to build ANY `.o` file from its
corresponding `.cpp` file.

`%` is the wildcard — matches any name. So `%.o: %.cpp` means:
> "to build `X.o`, compile `X.cpp`"

The compile command:
- `-c` → compile only, do NOT link. Produces a `.o` file.
- `$<` → automatic variable meaning **the first dependency** (the `.cpp` file)
- `$@` → automatic variable meaning **the target** (the `.o` file)
- `-MMD` → while compiling, generate a `.d` dependency file
- `-MP` → add phony targets for headers (prevents errors if a header is deleted)

Example expansion for `main.cpp`:
```bash
c++ -Wall -Wextra -Werror -std=c++98 -I./include -MMD -MP -c main.cpp -o main.o
```

---

```makefile
-include $(DEPS)
```

This includes all `.d` files into the Makefile. The `-` prefix means:
> "if the `.d` files do not exist yet (first build), ignore the error and continue"

**What are `.d` files?**

When `-MMD` compiles `HttpParser.cpp`, it generates `HttpParser.d` containing:
```makefile
src/parser/HttpParser.o: src/parser/HttpParser.cpp \
  include/HttpParser.hpp \
  include/WebservContracts.hpp \
  include/const.hpp \
  include/utils.hpp
```

This tells make: "`HttpParser.o` depends not just on `HttpParser.cpp` but also on
these header files." If you change `const.hpp`, make knows to recompile every `.o`
that included it — without you having to track this manually.

Without `.d` files, changing a header would not trigger recompilation of `.cpp` files
that include it — you would get stale builds with mysterious bugs.

---

```makefile
clean:
	rm -f $(OBJS) $(DEPS)
```

Deletes all `.o` and `.d` files. The binary `webserv` is kept.
`-f` means "no error if files do not exist".

Use when: you want to force recompilation of all source files next time you run `make`.

---

```makefile
fclean: clean
	rm -f $(NAME)
```

`fclean` depends on `clean` — so it runs `clean` first (deletes `.o` and `.d`),
then also deletes the binary `webserv`.

Use when: you want a completely clean slate — no build artifacts at all.

---

```makefile
re: fclean all
```

`re` depends on `fclean` then `all` — full clean rebuild in one command.

Use when: something weird is happening and you want to be absolutely sure everything
is recompiled from scratch.

---

```makefile
.PHONY: all clean fclean re
```

Declares `all`, `clean`, `fclean`, `re` as **phony targets** — targets that are
NOT files on disk.

Without `.PHONY`: if someone creates a file called `clean` in the project directory,
`make clean` would see that `clean` exists, assume it is up to date, and do nothing.
`.PHONY` tells make: "this target is always a command to run, never a file to check."

---

## The full build flow — what happens when you type `make`

```
make
  → goal: build "webserv"
  → webserv needs: main.o ConfigParser.o Server.o HttpParser.o ...
  → for each .o:
      → does the .o exist? is it newer than its .cpp and all headers?
      → NO → compile: c++ -c HttpParser.cpp -o HttpParser.o  (also creates HttpParser.d)
      → YES → skip (already up to date)
  → all .o files ready → link: c++ main.o ConfigParser.o ... -o webserv
  → print: [BUILD] webserv ready
```

**Second `make` immediately after:**
```
make
  → webserv exists and is newer than all .o files
  → nothing to do
  → make: 'webserv' is up to date
```

**After changing one file — `HttpParser.cpp`:**
```
make
  → HttpParser.o is older than HttpParser.cpp → recompile HttpParser.o only
  → all other .o files are still up to date → skip
  → re-link → new webserv binary
```

This is the whole point of Make — **only recompile what changed**.

---

## Key concepts summary

| Concept | Symbol | Meaning |
|---|---|---|
| Variable | `NAME := webserv` | Store a value, reuse with `$(NAME)` |
| Pattern substitution | `$(SRCS:.cpp=.o)` | Replace extension in a list |
| Pattern rule | `%.o: %.cpp` | How to build any .o from its .cpp |
| Automatic variable | `$<` | First dependency (the .cpp) |
| Automatic variable | `$@` | The target (the .o) |
| Phony target | `.PHONY` | This is a command, not a file |
| Dependency files | `.d` | Track which headers each .o depends on |
| Silent command | `@echo` | Run but don't print the command itself |
| Line continuation | `\` | List continues on next line |
