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

## Language

The [compiler](cc.h) accepts one `int main(void)` or `int main()` function. It emits private instructions for a [checked interpreter](vm.h). Programs use signed 32-bit integers. They have no native entry point, host calls, memory addresses or access to files, devices or the network.

| Construct | Accepted forms |
| --- | --- |
| Local variables | `int x = 0;` with an initializer. Block scope, no shadowing. |
| Arithmetic | Decimal literals, parentheses, unary `+`, `-`, `!`, binary `+`, `-`, `*`, `/` and `%` |
| Comparisons | `==`, `!=`, `<`, `<=`, `>`, `>=` |
| Statements | `=`, `+=`, `-=`, `*=`, postfix `i++` and `i--`, `return` |
| Control | `if` with optional `else`, `while` and three-part `for` with a declaration or assignment, condition and step. Bodies require braces. |
| Text | `//` and `/* */` comments. `puts("text")` prints a plain ASCII literal. Multiple calls share one line. The optional `#include <stdio.h>` is recognized without opening a file. |

The subset excludes other headers, macros, pointers, arrays, assembly, other functions, floating point and string escapes. The compiler accepts up to 2,048 bytes of ASCII source, 16 simultaneous locals, 16 levels of nesting and 256 instructions including an implicit zero return. The interpreter stops after 4,096 steps. Output holds 47 characters. Integer overflow, a zero divisor or a limit violation stops the run and reports an error. Native offers other work a turn every 64 tokens during compilation and every 128 instructions during execution.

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

[Upstream TinyCC](https://bellard.org/tcc/tcc-doc.html#Libtcc) generates machine code. The on-device compiler supports the language above. Running a general C compiler and the resulting programs would require isolation for both, checked memory, bounded execution and fault recovery.
