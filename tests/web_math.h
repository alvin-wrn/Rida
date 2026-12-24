/* Checks of equations. Included by web_test.c. The sizes hold for Cambria Math, which every Windows has. */

#define EQ(s) "<p style='margin:0'><math>" s "</math></p>"
#define BLOCK(s) "<math display=block>" s "</math>"

static float middle(Text t) { return t.y + t.h / 2; }

static void equation_text(const char *html, const char *wanted) {
    PAGE(html);
    Text t;
    memset(&t, 0, sizeof(t));
    web_doc_text(p.doc, on_text, &t);
    CHECK(!strcmp(k_buf_cstr(&t.all), wanted));
    if (strcmp(k_buf_cstr(&t.all), wanted)) printf("  gives %s\n", k_buf_cstr(&t.all));
    k_buf_free(&t.all);
    DONE;
}

static void equations(void) {
    /* a half is not 12: its LaTeX is given, when it is known and the letters are not enough */
    equation_text("<p>a <math alttext='\\frac{1}{2}'><mfrac><mn>1</mn><mn>2</mn></mfrac></math>, b</p>", "a $\\frac{1}{2}$, b|");
    equation_text("<math display='block' alttext='x^2'><msup><mi>x</mi><mn>2</mn></msup></math><p>b</p>", "$$x^2$$|b|");
    equation_text("<p><math alttext='\\alpha'><mi>&#945;</mi></math></p>", "\xCE\xB1|");
    equation_text("<p><math alttext='one half'><mfrac><mn>1</mn><mn>2</mn></mfrac></math></p>", "12|");
    equation_text("<p><math><mfrac><mn>1</mn><mn>2</mn></mfrac></math></p>", "12|");
    /* broken in several lines it is said once */
    equation_text("<p style='width:60px'><math alttext='a^2+b+c+d=e'><msup><mi>a</mi><mn>2</mn></msup><mo>+</mo><mi>b</mi><mo>+</mo><mi>c</mi><mo>+</mo><mi>d</mi><mo>=</mo><mi>e</mi></math> z</p>", "$a^2+b+c+d=e$|z|");    { /* a fraction: one over the other, centred, with a bar between */
        PAGE(BLOCK("<mfrac><mi>num</mi><mi>d</mi></mfrac>"));
        Text a = word(&p, "num"), b = word(&p, "d");
        CHECK(a.found && b.found && middle(b) > middle(a) + 15 && fabsf(a.x + a.w / 2 - b.x - b.w / 2) < 1 && fabsf(a.x + a.w / 2 - 200) < 1);
        DONE;
    }
    {
        PAGE(EQ("<mi>x</mi><msubsup><mi>y</mi><mn>1</mn><mn>2</mn></msubsup>"));
        Text x = word(&p, "x"), one = word(&p, "1"), two = word(&p, "2");
        CHECK(two.y + two.h * 0.8f < x.y + x.h * 0.8f - 5 && one.y + one.h * 0.8f > x.y + x.h * 0.8f + 2 && one.w < 10 && fabsf(one.x - two.x) < 4);
        DONE;
    }
    { /* the sign of a root covers what is inside */
        PAGE("<div style='color:#112233'>" BLOCK("<msqrt><mspace width='100px' height='60px' depth='40px'/></msqrt>") "</div>");
        Rect r = find(&p, 0x112233);
        CHECK(r.w > 105 && r.w < 140 && r.h >= 100 && r.h < 125);
        DONE;
    }
    { /* brackets grow, unless told not to */
        PAGE("<div style='color:#112233;font-size:40px'>" BLOCK("<mo>[</mo><mspace height='50px' depth='40px'/>") "</div><div style='color:#445566'>" BLOCK("<mo stretchy='false'>[</mo><mspace height='50px' depth='40px'/>") "</div>");
        CHECK(find(&p, 0x112233).h > 75 && find(&p, 0x112233).h < 115 && find(&p, 0x445566).h < 30);
        DONE;
    }
    {
        PAGE(BLOCK("<mtable columnalign='left right'><mtr><mtd><mn>1</mn></mtd><mtd><mn>22222</mn></mtd></mtr><mtr><mtd><mn>33333</mn></mtd><mtd><mn>4</mn></mtd></mtr></mtable>"));
        Text a = word(&p, "1"), b = word(&p, "22222"), c = word(&p, "33333"), d = word(&p, "4");
        CHECK(fabsf(a.x - c.x) < 1 && fabsf(b.x + b.w - d.x - d.w) < 1 && fabsf(a.y - b.y) < 1 && c.y > a.y + 15 && b.x > c.x + c.w);
        DONE;
    }
    { /* a cell of two rows stands between them */
        PAGE(BLOCK("<mtable><mtr><mtd rowspan=2><mn>1</mn></mtd><mtd><mn>2</mn></mtd></mtr><mtr><mtd><mn>3</mn></mtd></mtr></mtable>"));
        Text a = word(&p, "1"), b = word(&p, "2"), c = word(&p, "3");
        CHECK(fabsf(b.x - c.x) < 1 && middle(a) > middle(b) + 3 && middle(a) < middle(c) - 3);
        DONE;
    }
    { /* limits over and under when there is room, at the side in a line */
        PAGE(BLOCK("<munderover><mo>&#x2211;</mo><mn>1</mn><mn>9</mn></munderover>") EQ("<munderover><mo>&#x2211;</mo><mn>2</mn><mn>8</mn></munderover>"));
        Text a = word(&p, "1"), b = word(&p, "9"), c = word(&p, "2"), d = word(&p, "8"), s = word(&p, "\xE2\x88\x91");
        CHECK(fabsf(a.x + a.w / 2 - b.x - b.w / 2) < 3 && a.y > b.y + 30 && a.x > s.x && c.y > d.y && c.y < d.y + 25);
        DONE;
    }
    { /* a brace as wide as what it covers */
        PAGE("<div>" BLOCK("<munder><mspace width='150px' height='10px'/><mo mathcolor='#112233'>&#x23DF;</mo></munder>") BLOCK("<mover><mspace width='90px' height='10px'/><mo mathcolor='#445566'>&#xAF;</mo></mover>") "</div>");
        CHECK(abs(find(&p, 0x112233).w - 150) < 12 && find(&p, 0x112233).h < 15 && abs(find(&p, 0x445566).w - 90) < 2);
        DONE;
    }
    { /* long ones go on in another line, after a sign */
        PAGE("<div style='width:120px'>" EQ("<mi>aaaa</mi><mo>=</mo><mi>bbbb</mi><mo>+</mo><mi>cccc</mi><mo>+</mo><mi>dddd</mi>") "</div>");
        CHECK(word(&p, "dddd").y > word(&p, "aaaa").y + 15 && word(&p, "dddd").x < 60);
        DONE;
    }
    { /* the text stays what was written; the letters shown are others */
        PAGE(EQ("<mi>x</mi><mo>-</mo><mi mathvariant='double-struck'>R</mi><mtext>if <i>so</i></mtext>") "after");
        CHECK(word(&p, "x").found && word(&p, "R").found && word(&p, "so").found && word(&p, "after").found);
        CHECK(web_math_letter('x', 2) == 0x1D465 && web_math_letter('h', 2) == 0x210E && web_math_letter('R', 4) == 0x211D && web_math_letter(0x3C0, 3) == 0x1D745 && web_math_letter('5', 1) == 0x1D7D3);
        DONE;
    }
    { /* hidden things take room; negative spaces give it back */
        PAGE(EQ("<mi>a</mi><mphantom><mi>wwwww</mi></mphantom><mi>b</mi>") EQ("<mi>c</mi><mspace width='50px'/><mspace width='-50px'/><mi>d</mi>"));
        CHECK(word(&p, "b").x > word(&p, "a").x + 50 && !word(&p, "wwwww").found && word(&p, "d").x < word(&p, "c").x + 15);
        DONE;
    }
    { /* written from the right */
        PAGE("<p style='margin:0'><math dir=rtl><mi>a</mi><mo>+</mo><mi>b</mi></math></p>");
        CHECK(word(&p, "b").x < word(&p, "a").x);
        DONE;
    }
    { /* without lines of a font made for tall signs */
        PAGE("<p style='margin:0'>one <math><mi>x</mi></math><p style='margin:0'>two");
        CHECK(word(&p, "two").y - word(&p, "one").y < 32);
        DONE;
    }
}

static const char *const math_bits[] = {
    "<math display=block><mfrac linethickness=3><msqrt><mi>x</mi><mo>+</mo><mn>1</mn></msqrt><mroot><mi>y</mi><mn>3</mn></mroot></mfrac><mo>=</mo><mrow><mo>(</mo><mtable columnlines='solid none' frame=solid rowlines=dashed><mtr><mtd columnspan=3 rowspan=9>a</mtd></mtr><mlabeledtr><mtd>1</mtd><mtd><mi>b</mi></mtd></mlabeledtr></mtable><mo>}</mo></mrow></math>",
    "<math><munderover accent=true><mo largeop=true>&#x222B;</mo><mo>&#x23DF;</mo><mover><mi>x</mi><mo>~</mo></mover></munderover><mmultiscripts><mi>T</mi><none/><mi>i</mi><mprescripts/><mi>j</mi></mmultiscripts><mo minsize=9em maxsize=1ex>|</mo><mfenced open='[' separators=';,'><mi>a</mi><mi>b</mi><mi>c</mi></mfenced></math>",
    "<math dir=rtl mathvariant=fraktur><menclose notation='circle longdiv updiagonalstrike'><mpadded width='-50%height' lspace=2em voffset=-1ex><ms>q</ms></mpadded></menclose><mspace width=-9em /><mstyle scriptlevel=+1 displaystyle=true mathsize=200%><mtext>t<table><td>u</table></mtext></mstyle>loose<semantics><mi>s</mi><annotation>n</annotation></semantics></math>"};