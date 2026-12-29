# Running C in Notepad

Open Notepad, type the example below and press **F5**, or choose **Run → Run C subset**. A dialog shows the return value and any output. Press Enter to return to the same document. F5 still opens Settings outside Notepad.

```c
#include <stdio.h>
int main(void) {
    puts("Hello from Native!");
    int total = 0;
    for (int i = 1; i <= 10; i++) {
        total += i;
    }
    return total;
}
```

The answer is 55. Change 10 to 20, run again and the answer becomes 210. An installed [Counter](examples/counter.c) sample opens in an unsaved copy. Save that copy under Documents to retain changes. Opening a sample leaves existing unsaved work alone.

## F5 language

The [F5 compiler](cc.h) accepts one `int main(void)` or `int main()` function. It emits private instructions for a [checked interpreter](vm.h). Programs use signed 32-bit integers. They have no native entry point, host calls, memory addresses or access to files, devices or the network.

| Construct | Accepted forms |
| --- | --- |
| Local variables | `int x = 0;` with an initializer. Block scope, no shadowing. |
| Arithmetic | Decimal literals, parentheses, unary `+`, `-`, `!`, binary `+`, `-`, `*`, `/` and `%` |
| Comparisons | `==`, `!=`, `<`, `<=`, `>`, `>=` |
| Statements | `=`, `+=`, `-=`, `*=`, postfix `i++` and `i--`, `return` |
| Control | `if` with optional `else`, `while` and three-part `for` with a declaration or assignment, condition and step. Bodies require braces. |
| Text | `//` and `/* */` comments. `puts("text")` prints a plain ASCII literal. Multiple calls share one line. The optional `#include <stdio.h>` is recognized without opening a file. |

The subset excludes other headers, macros, pointers, arrays, assembly, other functions, floating point and string escapes. The compiler accepts up to 2,048 bytes of ASCII source, 16 simultaneous locals, 16 levels of nesting and 256 instructions including an implicit zero return. The interpreter stops after 4,096 steps. Output holds 47 characters. Integer overflow, a zero divisor or a limit violation stops the run and reports an error. Native offers other work a turn every 64 tokens during compilation and every 128 instructions during execution.

## TinyCC in Notepad

The default build includes TinyCC. Set `NATIVE_TINYCC=0` when building to omit it. In Notepad, open **Run → Run with TinyCC**. Both compilation and execution happen locally in a bounded RV64 guest. F5 still selects the smaller language above.

```c
#include <stdio.h>
#define COUNT 4

int total(int *p, int count) {
    int sum = 0;
    for (int i = 0; i < count; i++) sum += p[i];
    return sum;
}

int main(void) {
    int values[] = { 3, 5, 8, 13 };
    puts("Sum of four integers");
    return total(values, COUNT);
}
```

This returns 29. Edit the array and select **Run with TinyCC** again to compile the updated text. The document may be unsaved. A fresh guest is created for each run. A fault or instruction limit returns control to Notepad with the document intact.

TinyCC supports functions, recursion, integer arithmetic, structs, macros, arrays and pointers into guest memory. The guest supplies only a virtual `stdio.h` and `puts`. The dialog shows the last line of output or the first diagnostic, up to 47 printable characters. Compiler warnings stop the run. Unsupported operations include general libc, floating point, inline assembly and file access. The included TinyCC RISC-V backend also has incomplete code generation for some valid C expressions. The compiler and program share an 8 KiB source limit, 4 MiB of temporary guest RAM and a budget of 16 million guest instructions. No object is saved, installed or executed by the host processor. See [the guest build notes and license](tiny/README.md).

## Host checks

From `source/native` on Linux or WSL, use the same source compiler and interpreter as Notepad.

```sh
mkdir -p build
cc -std=c11 -O2 -Wall -Wextra dev/run.c -o build/native-c
build/native-c dev/examples/counter.c
bash dev/check.sh
CC=clang bash dev/check.sh
```

Set `TCC` to a TinyCC executable to cross-check the fixed Counter sample on the host. The test links that sample's object with the host compiler. No external object enters the on-device interpreter. For the separate native application ABI, `bash apps/build.sh build` builds the pinned Elapsed fixtures.

Use `bash dev/tiny/check.sh` to run the actual on-device TinyCC guest and interpreter on the host with sanitizers. `NATIVE_TINYCC=1 bash dev/check.sh` runs both compiler suites.
