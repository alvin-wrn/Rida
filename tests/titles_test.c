/* Which of the titles that files bring are taken for real ones. */
#include "library/titles.h"

#include <stdio.h>

static int checks, failed;
#define REAL(title, file) (checks++, title_is_real(title, file) ? 0 : (failed++, printf("FAIL %d: refused  %s\n", __LINE__, title)))
#define FALSE_ONE(title, file) (checks++, !title_is_real(title, file) ? 0 : (failed++, printf("FAIL %d: accepted  %s\n", __LINE__, title)))

int main(void) {
    const char *file = "Rivers of the North - Ada Bell - 2e";
    REAL("Rivers of the North", file);
    REAL("Rivers of the North, 2nd Edition", file);
    REAL("RIVERS", file);
    REAL("Another name altogether", file);
    REAL("Dune", "herbert 1965");
    REAL("Dune", "9780441");
    REAL("Dune", "scan");
    REAL("Fluid-Dynamics", "Fluid Dynamics - Ada Bell - 3e");
    REAL("ASP.NET in short", file);
    REAL("Microsoft Word 2019 step by step", file);
    REAL("Document design", file);
    REAL("Untitled love story", file);
    REAL("The cover", file);
    REAL("Title: a history of names", file);
    REAL("Manual A1-60BB-000", file);
    REAL("MISRA C:2012", "misra");
    REAL("\xE8\xA5\xBF\xE6\xB8\xB8\xE8\xAE\xB0", "Journey to the West - Wu Cheng'en"); /* in its own language */
    REAL("\xD0\x98\xD0\xB4\xD0\xB8\xD0\xBE\xD1\x82", "The Idiot - Dostoevsky");

    FALSE_ONE("", file);
    FALSE_ONE("   ", file);
    FALSE_ONE("()", file);
    FALSE_ONE("19810002524", file);
    FALSE_ONE("%07/01/2002%11/15/2004%2%%CHANGE", file);
    FALSE_ONE("CD Title:", file);
    FALSE_ONE("CD Title: ", file);
    FALSE_ONE("Published By", file);
    FALSE_ONE("Scribd", file);
    FALSE_ONE("Untitled", file);
    FALSE_ONE("Untitled-2", file);
    FALSE_ONE("untitled", "x");
    FALSE_ONE("Sin t\xC3\xADtulo 1", file);
    FALSE_ONE("DjVu Document", file);
    FALSE_ONE("cover", file);
    FALSE_ONE("Microsoft Word", file);
    FALSE_ONE("Microsoft Word - notes", file);
    FALSE_ONE("draft CD.p65", file);
    FALSE_ONE("root.dvi", file);
    FALSE_ONE("Rivers of the North.QXD", file);
    FALSE_ONE("D:\\Books\\Volume 12\\00_cover", file);
    FALSE_ONE("https://example.org/a", file);
    FALSE_ONE("Rivers.Of.The.North.eBook-ABC", file);
    FALSE_ONE("AFM", file);
    FALSE_ONE("Bell_lop", file);
    printf("%d checks, %d failed\n", checks, failed);
    return failed != 0;
}
