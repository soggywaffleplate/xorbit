/* 1.0: the paste page's code check (its codeRead, tools/dolltest/page_code.cjs) must say what the FM1's reader says:
 * this prints "code<TAB>e8_parse's result" for each line of a file, for a diff with the page's
 *   cc -I. tests/codeparity.c e8eng.c -o codeparity && ./codeparity tests/codeparity.list */
#include <stdio.h>
#include <string.h>
#include "e8eng.h"
int main(int argc, char **argv)
{
    char line[512];
    FILE *f = fopen(argv[1], "r");
    while (f && fgets(line, sizeof line, f)) {
        e8_prog_t p;
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0])
            continue;
        printf("%s\t%d\n", line, e8_parse(line, &p) < 0 ? -1 : e8_parse(line, &p));
    }
    return 0;
}
