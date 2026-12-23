/* Checks of shapes, filters, masks, border images and the rest of SVG. Part of web_test.c. */

/* Each channel within `by` of the expected one. */
static int near_color(const Page *p, int x, int y, u32 rgb, int by) {
    u32 c = at(p, x, y);
    for (int k = 0; k < 24; k += 8)
        if (abs((int)(c >> k & 255) - (int)(rgb >> k & 255)) > by) return printf("  %d,%d is #%06X, expected #%06X\n", x, y, c, rgb), 0;
    return 1;
}

#define SVG "<svg style='display:block' width=200 height=100 viewBox='0 0 200 100'>"

static void shapes(void) {
    {
        PAGE("<div style='width:100px;height:100px;background:#112233;clip-path:circle(50px)'></div>");
        CHECK(at(&p, 50, 50) == 0x112233 && at(&p, 3, 3) == 0xFFFFFF && at(&p, 50, 2) == 0x112233 && at(&p, 96, 96) == 0xFFFFFF);
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:100px;background:#112233;clip-path:inset(10px 20px 30px 5px)'></div>");
        CHECK(is(&p, 0x112233, 5, 10, 75, 60));
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:100px;border:10px solid #445566;background:#112233;clip-path:polygon(0 0,50% 0,50% 100%,0 100%) padding-box'></div>");
        CHECK(is(&p, 0x112233, 10, 10, 50, 100) && find(&p, 0x445566).w == 0);
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:100px;background:#112233;clip-path:path(\"M10 10h20v20h-20z\")'></div>");
        CHECK(is(&p, 0x112233, 10, 10, 20, 20));
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:100px;background:#112233;clip-path:xywh(10px 20% 50% 20px)'></div>");
        CHECK(is(&p, 0x112233, 10, 20, 50, 20));
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:50px;background:#112233;clip-path:url(#c)'></div><svg width=0 height=0><clipPath id=c clipPathUnits=objectBoundingBox><rect width=.5 height=1 /></clipPath></svg>");
        CHECK(is(&p, 0x112233, 0, 0, 50, 50));
        DONE;
    }

    /* the first line meets the narrow end of a triangle, the last its foot */
    {
        PAGE("<div style='float:left;width:96px;height:96px;shape-outside:polygon(0 0,100% 100%,0 100%)'></div>aa bb<br>cc<br>dd<br>ee<br>ff");
        CHECK(fabsf(word(&p, "aa").x - 24) < 0.6f && fabsf(word(&p, "cc").x - 48) < 0.6f && fabsf(word(&p, "ee").x - 96) < 0.6f && word(&p, "ff").x < 1);
        DONE;
    }
    {
        PAGE("<div style='float:right;width:96px;height:96px;shape-outside:inset(0 0 0 50%);shape-margin:10px'></div><p style='margin:0;text-align:right'>aa");
        Text t = word(&p, "aa");
        CHECK(fabsf(t.x + t.w - 342) < 1);
        DONE;
    }
    {
        PAGE("<div style='float:left;width:100px;height:48px;shape-outside:linear-gradient(90deg,#000 50%,transparent 50%)'></div>aa");
        CHECK(fabsf(word(&p, "aa").x - 50) < 1);
        DONE;
    }
}

static void painted_effects(void) {
    {
        PAGE("<div style='width:50px;height:50px;background:#ff0000;filter:grayscale(1)'></div><div style='width:50px;height:50px;background:#204060;filter:invert(1)'></div>");
        CHECK(near_color(&p, 25, 25, 0x363636, 2) && near_color(&p, 25, 75, 0xDFBF9F, 2));
        DONE;
    }
    {
        PAGE("<div style='margin:30px;width:60px;height:60px;background:#000;filter:blur(4px)'></div>");
        CHECK(near_color(&p, 60, 60, 0, 3) && near_color(&p, 30, 60, 0x808080, 20) && near_color(&p, 26, 60, 0xD7D7D7, 24) && at(&p, 10, 60) == 0xFFFFFF);
        DONE;
    }
    {
        PAGE("<div style='width:20px;height:20px;background:#112233;filter:drop-shadow(30px 0 0 #445566)'></div>");
        CHECK(is(&p, 0x112233, 0, 0, 20, 20) && is(&p, 0x445566, 30, 0, 20, 20));
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:20px;background:#000;mask-image:linear-gradient(90deg,#000 50%,transparent 50%)'></div>");
        CHECK(is(&p, 0x000000, 0, 0, 50, 20));
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:100px;background:#112233;-webkit-mask:url(dot.svg) no-repeat 20px 30px'></div>");
        CHECK(is(&p, 0x112233, 20, 30, 10, 10));
        DONE;
    }
    {
        PAGE("<div style='width:40px;height:20px;background:#112233;mask:url(missing.png)'></div>");
        CHECK(is(&p, 0x112233, 0, 0, 40, 20)); /* nothing is lost with the picture */
        DONE;
    }
    {
        PAGE("<div style='width:100px;height:50px;background:#112233;mask:url(#m)'></div><svg width=0 height=0><mask id=m><rect width=30 height=50 fill=white /><rect x=30 width=30 height=50 fill=black /></mask></svg>");
        CHECK(is(&p, 0x112233, 0, 0, 30, 50));
        DONE;
    }
    {
        PAGE("<div style='width:50px;height:20px;background:#112233;mask:linear-gradient(#000,#000) 0 0/30px 20px no-repeat,linear-gradient(#000,#000) 20px 0/30px 20px no-repeat;mask-composite:exclude'></div>");
        CHECK(at(&p, 10, 10) == 0x112233 && at(&p, 25, 10) == 0xFFFFFF && at(&p, 40, 10) == 0x112233);
        DONE;
    }

    /* a background seen through the letters */
    {
        PAGE("<div style='font:bold 80px/100px Arial;width:200px;background:linear-gradient(90deg,#f00 50px,#00f 50px);-webkit-background-clip:text;color:transparent'>MM</div>");
        Rect a = find(&p, 0xFF0000), b = find(&p, 0x0000FF);
        CHECK(a.x > 2 && a.x < 12 && a.x + a.w == 50 && b.x == 50 && b.x + b.w > 110 && b.x + b.w < 140 && a.y > 10 && at(&p, 190, 50) == 0xFFFFFF);
        DONE;
    }
    {
        PAGE("a <span style='background:#123456;background-clip:text;color:transparent;font:bold 60px/70px Arial'>HH</span>");
        CHECK(find(&p, 0x123456).w > 50 && at(&p, 25, 5) == 0xFFFFFF);
        DONE;
    }

    /* inline boxes fade as a whole: the letters do not show the ground through */
    {
        PAGE("<span style='opacity:.5;background:#000'>\xC2\xA0\xC2\xA0<b style='background:#fff'>\xC2\xA0\xC2\xA0\xC2\xA0</b></span>");
        CHECK(near_color(&p, 3, 12, 0x808080, 2) && at(&p, 20, 12) == 0xFFFFFF);
        DONE;
    }

    {
        PAGE("<div style='width:40px;height:40px;border:10px solid red;border-image:linear-gradient(#112233,#112233) 1'></div>");
        CHECK(at(&p, 5, 30) == 0x112233 && at(&p, 55, 30) == 0x112233 && at(&p, 30, 30) == 0xFFFFFF && find(&p, 0xFF0000).w == 0);
        DONE;
    }
    {
        PAGE("<div style='margin:20px;width:40px;height:40px;border:10px solid red;border-image:linear-gradient(#112233,#112233) 1 fill/5px/10px'></div>");
        CHECK(is(&p, 0x112233, 10, 10, 80, 80));
        DONE;
    }
    {
        PAGE("<div style='width:40px;height:40px;border:10px solid #445566;border-image:url(missing.png) 1'></div>");
        CHECK(is(&p, 0x445566, 0, 0, 60, 60));
        DONE;
    }
    {
        PAGE("<div style='border-image:linear-gradient(red,red) 1;border:10px solid #445566;width:10px;height:10px'></div>");
        CHECK(is(&p, 0x445566, 0, 0, 30, 30)); /* the shorthand puts it back to nothing */
        DONE;
    }
}

static void drawings(void) {
    {
        PAGE(SVG "<pattern id=p width=20 height=20 patternUnits=userSpaceOnUse><rect width=10 height=20 fill='#112233'/></pattern><rect width=60 height=60 fill='url(#p)'/></svg>");
        CHECK(at(&p, 5, 30) == 0x112233 && at(&p, 15, 30) == 0xFFFFFF && at(&p, 45, 50) == 0x112233 && at(&p, 65, 30) == 0xFFFFFF);
        DONE;
    }
    {
        PAGE(SVG "<marker id=m markerWidth=10 markerHeight=10 refX=5 refY=5 markerUnits=userSpaceOnUse><rect width=10 height=10 fill='#112233'/></marker><path d='M20 50H100' stroke='#445566' stroke-width=2 marker-end='url(#m)'/></svg>");
        CHECK(is(&p, 0x112233, 95, 45, 10, 10) && find(&p, 0x445566).x == 20);
        DONE;
    }
    {
        PAGE(SVG "<marker id=m markerWidth=4 markerHeight=2 refY=1 orient=auto><rect width=4 height=2 fill='#112233'/></marker><path d='M50 10V40' stroke='#445566' stroke-width=5 style='marker:url(#m)' fill=none /></svg>");
        CHECK(find(&p, 0x112233).x == 45 && find(&p, 0x112233).y == 10 && find(&p, 0x112233).w == 10 && find(&p, 0x112233).h == 50);
        DONE;
    }
    {
        PAGE(SVG "<mask id=m><rect width=200 height=100 fill='#fff'/><circle cx=50 cy=50 r=20 /></mask><rect width=100 height=100 fill='#112233' mask='url(#m)'/></svg>");
        CHECK(at(&p, 50, 50) == 0xFFFFFF && at(&p, 5, 5) == 0x112233 && at(&p, 50, 75) == 0x112233);
        DONE;
    }
    {
        PAGE(SVG "<clipPath id=c><rect width=30 height=30 /><rect x=20 y=20 width=30 height=30 /></clipPath><rect width=100 height=100 fill='#112233' clip-path='url(#c)'/></svg>");
        CHECK(is(&p, 0x112233, 0, 0, 50, 50) && at(&p, 40, 10) == 0xFFFFFF && at(&p, 25, 25) == 0x112233);
        DONE;
    }
    {
        PAGE(SVG "<filter id=f><feOffset dx=30 dy=10 /></filter><rect x=10 y=10 width=20 height=20 fill='#112233' filter='url(#f)'/></svg>");
        CHECK(find(&p, 0x112233).w == 0); /* outside of the region: cut */
        DONE;
    }
    {
        PAGE(SVG "<filter id=f x=0 y=0 width=3 height=3 color-interpolation-filters=sRGB><feOffset dx=30 dy=10 result=o /><feFlood flood-color='#445566'/><feComposite in2=o operator=in /><feMerge><feMergeNode/><feMergeNode in=SourceGraphic /></feMerge></filter><rect x=10 y=10 width=20 height=20 fill='#112233' filter='url(#f)'/></svg>");
        CHECK(is(&p, 0x112233, 10, 10, 20, 20) && is(&p, 0x445566, 40, 20, 20, 20));
        DONE;
    }
    {
        PAGE(SVG "<filter id=f><feColorMatrix color-interpolation-filters=sRGB values='0 0 1 0 0 0 1 0 0 0 1 0 0 0 0 0 0 0 1 0'/></filter><rect width=20 height=20 fill='#112233' filter='url(#f)'/></svg>");
        CHECK(near_color(&p, 10, 10, 0x332211, 1));
        DONE;
    }
    {
        PAGE("<div style='width:40px;height:20px;background:#112233;filter:url(#f)'></div><svg width=0 height=0><filter id=f color-interpolation-filters=sRGB><feComponentTransfer><feFuncR type=discrete tableValues='1 0'/></feComponentTransfer></filter></svg>");
        CHECK(near_color(&p, 20, 10, 0xFF2233, 1));
        DONE;
    }
    {
        PAGE(SVG "<radialGradient id=g gradientUnits=userSpaceOnUse cx=50 cy=50 r=50 fx=20 fy=50><stop stop-color='#fff'/><stop offset=1 stop-color='#000'/></radialGradient><circle cx=50 cy=50 r=50 fill='url(#g)'/></svg>");
        CHECK(near_color(&p, 20, 50, 0xFFFFFF, 8) && near_color(&p, 60, 50, 0x808080, 6) && near_color(&p, 97, 50, 0x0A0A0A, 12));
        DONE;
    }
    {
        PAGE(SVG "<linearGradient id=g x2=.25 spreadMethod=reflect><stop stop-color='#000'/><stop offset=1 stop-color='#fff'/></linearGradient><rect width=200 height=20 fill='url(#g)'/></svg>");
        CHECK(near_color(&p, 1, 10, 0, 8) && near_color(&p, 50, 10, 0xFFFFFF, 8) && near_color(&p, 99, 10, 0, 8) && near_color(&p, 149, 10, 0xFFFFFF, 8));
        DONE;
    }
    {
        PAGE(SVG "<path id=t d='M50 90V10' fill=none /><text font-size=20 fill='#112233'><textPath href='#t'>IIIIIIII</textPath></text></svg>");
        Rect r = find(&p, 0x112233);
        CHECK(r.h > 35 && r.w < 18 && r.x > 30 && r.x + r.w <= 51 && r.y + r.h <= 90);
        DONE;
    }
    {
        PAGE(SVG "<text x='10 60 110' y=50 font-size=20 fill='#112233'>III</text></svg>");
        Rect r = find(&p, 0x112233);
        CHECK(r.x >= 10 && r.x < 14 && r.x + r.w > 111 && r.x + r.w < 117);
        DONE;
    }
    {
        PAGE(SVG "<foreignObject x=20 y=10 width=60 height=40><p style='margin:0;height:200px;background:#112233'>x</p></foreignObject></svg>");
        CHECK(is(&p, 0x112233, 20, 10, 60, 40));
        DONE;
    }
    {
        PAGE(SVG "<rect width=20 height=20 fill='#112233' style='transform:translate(30px,10px)'/><rect x=100 width=20 height=10 fill='#445566' style='transform-box:fill-box;transform-origin:center;transform:rotate(90deg)'/></svg>");
        CHECK(is(&p, 0x112233, 30, 10, 20, 20) && is(&p, 0x445566, 105, 0, 10, 15));
        DONE;
    }
    {
        PAGE(SVG "<rect x=10 y=10 width=40 height=40 fill='#112233' stroke='#445566' stroke-width=10 paint-order=stroke /></svg>");
        CHECK(is(&p, 0x112233, 10, 10, 40, 40) && is(&p, 0x445566, 5, 5, 50, 50));
        DONE;
    }
    /* things that refer to themselves or to each other */
    {
        PAGE(SVG "<mask id=a><rect width=90 height=90 fill=white mask='url(#b)'/></mask><mask id=b><rect width=90 height=90 fill=white mask='url(#a)'/></mask><rect width=50 height=50 mask='url(#a)'/>"
                 "<pattern id=q width=.5 height=.5><rect width=50 height=50 fill='url(#q)'/></pattern><rect width=50 height=50 fill='url(#q)'/>"
                 "<clipPath id=c clip-path='url(#c)'><rect width=9 height=9 clip-path='url(#c)'/></clipPath><rect width=50 height=50 clip-path='url(#c)'/>"
                 "<marker id=k><path d='M0 0L9 9' stroke=red marker-end='url(#k)'/></marker><path d='M0 0L9 9' marker-end='url(#k)'/>"
                 "<filter id=f><feImage href='#z'/></filter><rect id=z width=50 height=50 filter='url(#f)'/></svg>");
        CHECK(p.h > 0);
        DONE;
    }
}

static void subgrids(void) {
    {
        PAGE("<div style='display:grid;grid-template-columns:auto auto;justify-content:start;column-gap:10px'>"
             "<div style='display:grid;grid-column:1/3;grid-template-columns:subgrid'><i style='width:50px;height:10px;background:#010101'></i><i style='width:20px;height:10px;background:#020202'></i></div>"
             "<div style='display:grid;grid-column:1/3;grid-template-columns:subgrid'><i style='width:20px;height:10px;background:#030303'></i><i style='width:70px;height:10px;background:#040404'></i></div></div>");
        CHECK(is(&p, 0x010101, 0, 0, 50, 10) && is(&p, 0x020202, 60, 0, 20, 10) && is(&p, 0x030303, 0, 10, 20, 10) && is(&p, 0x040404, 60, 10, 70, 10));
        DONE;
    }
    {
        PAGE("<div style='display:grid;grid-template-columns:100px 100px;grid-template-rows:auto auto'>"
             "<div style='display:grid;grid-row:1/3;grid-template-rows:subgrid;padding-top:5px'><i style='height:30px;background:#010101'></i><i style='background:#020202'></i></div>"
             "<div style='display:grid;grid-row:1/3;grid-template-rows:subgrid'><i style='background:#030303'></i><i style='height:20px;background:#040404'></i></div></div>");
        CHECK(is(&p, 0x010101, 0, 5, 100, 30) && is(&p, 0x020202, 0, 35, 100, 20) && is(&p, 0x030303, 100, 0, 100, 35) && is(&p, 0x040404, 100, 35, 100, 20));
        DONE;
    }
    {
        PAGE("<div style='display:grid;grid-template-columns:[a] 40px [b] 40px [c] 40px'><div style='display:grid;grid-column:b/span 2;grid-template-columns:subgrid [x] [y]'>"
             "<i style='grid-column:y;height:10px;background:#010101'></i></div></div>");
        CHECK(is(&p, 0x010101, 80, 0, 40, 10));
        DONE;
    }
    {
        PAGE("<div style='display:grid;grid-template-columns:auto auto auto;align-items:baseline;justify-content:start'><b style='font-size:40px;line-height:50px'>big</b><i>low</i><u style='align-self:start'>top</u></div>");
        Text a = word(&p, "big"), b = word(&p, "low");
        CHECK(fabsf(a.y + a.h * 0.8f - b.y - b.h * 0.8f) < 5 && word(&p, "top").y < b.y - 8);
        DONE;
    }
    {
        PAGE("<div style='display:grid;grid-template-columns:repeat(auto-fit,minmax(50px,1fr))'><i style='height:10px;background:#010101'></i></div>");
        CHECK(is(&p, 0x010101, 0, 0, 400, 10));
        DONE;
    }
    {
        PAGE("<p style='margin:40px 0 0'>a <ruby>base<rt>up<rtc>low</ruby>");
        Text up = word(&p, "up"), base = word(&p, "base"), low = word(&p, "low");
        CHECK(base.found && up.y + up.h <= base.y + 5 && low.y >= base.y + base.h - 5);
        DONE;
    }
}

/* Text in another direction than the page: positions and sizes. */
static void directions(void) {
    {
        PAGE("<div style='writing-mode:vertical-rl;height:100px;background:#010101'><i style='display:block;width:20px;height:50px;margin-right:7px;background:#020202'></i><i style='display:block;width:30px;background:#030303'></i></div>"
             "<i style='display:block;height:10px;background:#040404'></i>");
        CHECK(is(&p, 0x010101, 30, 0, 27, 100) && is(&p, 0x020202, 30, 0, 20, 50) && is(&p, 0x030303, 0, 0, 30, 100) && is(&p, 0x040404, 0, 100, 400, 10));
        DONE;
    }
    {
        PAGE("<div style='writing-mode:vertical-lr;height:100px;border-left:5px solid #050505;padding:3px 0 0 4px;background:#010101'><i style='display:block;width:20px;height:50px;margin-left:7px;background:#020202'></i>"
             "<i style='display:block;width:30px;background:#030303'></i></div>");
        CHECK(is(&p, 0x050505, 0, 0, 5, 103) && is(&p, 0x020202, 16, 3, 20, 50) && is(&p, 0x030303, 36, 3, 30, 100));
        DONE;
    }
    {
        PAGE("<div style='writing-mode:vertical-rl;height:100px'><div style='writing-mode:horizontal-tb;width:80px'><i style='display:block;width:20px;height:10px;background:#010101'></i><i style='display:block;height:10px;background:#020202'></i></div></div>");
        CHECK(is(&p, 0x010101, 0, 0, 20, 10) && is(&p, 0x020202, 0, 10, 80, 10));
        DONE;
    }
    { /* words where they are seen: down, down, up */
        PAGE("<table style='border-spacing:0'><tr><td style='padding:0;writing-mode:vertical-rl'>first word<td style='padding:0;writing-mode:vertical-lr'>uno dos<br>tres<td style='padding:0;writing-mode:sideways-lr'>bottom top</table>");
        Text a = word(&p, "first"), b = word(&p, "word"), c = word(&p, "uno"), d = word(&p, "tres"), e = word(&p, "bottom"), f = word(&p, "top");
        CHECK(a.found && b.y >= a.y + a.h - 1 && fabsf(a.x - b.x) < 1 && a.h > a.w);
        CHECK(d.x >= c.x + 20 && d.x < c.x + 28 && c.x > a.x);
        CHECK(e.y >= f.y + f.h - 1 && e.x > d.x);
        DONE;
    }
    { /* columns, floats and what is placed by hand */
        PAGE("<div style='writing-mode:vertical-lr;width:200px;height:100px;position:relative'><i style='position:absolute;left:150px;top:20px;width:10px;height:15px;background:#010101'></i>"
             "<i style='float:left;width:30px;height:40px;background:#020202'></i><i style='display:flow-root;width:20px;background:#030303'></i></div>");
        CHECK(is(&p, 0x010101, 150, 20, 10, 15) && is(&p, 0x020202, 0, 0, 30, 40) && is(&p, 0x030303, 0, 40, 20, 60));
        DONE;
    }
    { /* a gradient keeps its direction, a picture the way it stands */
        PAGE("<div style='writing-mode:vertical-rl;width:100px;height:50px;background:linear-gradient(to right,#ff0000 50%,#0000ff 50%);border-radius:20px 0 0 0'></div>");
        CHECK(near_color(&p, 30, 40, 0xFF0000, 3) && near_color(&p, 70, 40, 0x0000FF, 3) && near_color(&p, 1, 1, 0xFFFFFF, 3) && near_color(&p, 98, 1, 0x0000FF, 3));
        DONE;
    }
    { /* a whole page from left to right: starts on the left */
        PAGE("<style>body{writing-mode:vertical-lr}</style><p>alfa</p><p>beta</p>");
        Text a = word(&p, "alfa"), b = word(&p, "beta");
        CHECK(a.found && a.x < 40 && b.x > a.x + 20 && fabsf(a.y - b.y) < 1);
        DONE;
    }
    {
        PAGE("<table style='border-spacing:0'><tr><td style='padding:0'><i style='display:block;width:5px;height:90px;background:#010101'></i><td style='padding:0'>mid</table>");
        CHECK(fabsf(word(&p, "mid").y + word(&p, "mid").h / 2 - 45) < 5);
        DONE;
    }
}

static const char *const effect_bits[] = {
    "<div style='writing-mode:vertical-lr;columns:2;height:50px;border:3px solid'>a<ul><li>b</ul><table border=1><caption>c<tr><td style='writing-mode:sideways-lr'>d</table><p style='float:right;writing-mode:horizontal-tb'>e</div>",
    "<div style='writing-mode:sideways-rl;display:flex;position:fixed;top:1px'>a<b style='writing-mode:vertical-lr;transform:rotate(9deg);clip-path:circle(9px)'>b<i style='position:absolute'>c</i></b><ruby style='writing-mode:horizontal-tb'>d<rt>e</ruby></div>",
    "<style>body{writing-mode:vertical-lr}p{writing-mode:sideways-lr;filter:blur(1px);outline:2px solid}</style>",
    "<div style='display:grid;grid:auto auto/repeat(3,auto);align-items:baseline'><div style='display:grid;grid:subgrid/subgrid [a] [b];grid-area:1/2/3/4'><i style='grid-column:a/b;margin:3px'>s</i>t<b>u</b></div>v</div>",
    "<p><b>a<i>b</p><p>c</b>d<a href=x>e<table><tr><td>f</a>g<a href=y>h</table>i</i><ruby>r<rt>s<rtc>t<rt>u</ruby>",
    "<p style='clip-path:polygon(0 0,50% 99px,9px 9px) margin-box;filter:blur(2px) drop-shadow(1px 1px 3px red) url(#f) hue-rotate(1turn)'>fx</p>",
    "<div style='float:right;width:50px;height:60px;shape-outside:ellipse(farthest-side 9px at 1px 2px);shape-margin:5px'>s</div><p>some words around it</p>",
    "<b style='mask:url(dot.svg) 1px 2px/3px space,radial-gradient(#000,#0000) intersect;background:red;background-clip:text;color:#0000'>masked <i style='opacity:.3'>x</i></b>",
    "<div style='border:9px solid;border-image:url(dot.svg) 30% 2 fill/3px auto/1 round space'>b</div>",
    "<svg width=60 height=60><pattern id=g width=9 height=9 patternUnits=userSpaceOnUse patternTransform='skewX(20)'><circle r=5 /></pattern><mask id=m><use href='#h'/></mask>"
    "<marker id=k orient=auto viewBox='0 0 1 1'><path d='M0 0h1v1z'/></marker><path id=h d='M1 1C9 9 30 1 50 50z' fill='url(#g)' stroke=red mask='url(#m)' marker-start='url(#k)' marker-mid='url(#k)'/></svg>",
    "<svg width=70 height=30><filter id=f><feTurbulence baseFrequency=.1 numOctaves=2 stitchTiles=stitch /><feMorphology radius=2 /><feDiffuseLighting><feSpotLight x=9 y=9 z=9 /></feDiffuseLighting>"
    "<feConvolveMatrix order=3 kernelMatrix='1 2 3 4 5 6 7 8 9'/><feDisplacementMap in2=SourceAlpha scale=9 /><feTile/><feBlend mode=screen in2=SourceGraphic /></filter><rect width=30 height=20 filter='url(#f)'/></svg>",
    "<svg width=90 height=40 viewBox='0 0 90 40'><path id=t d='M0 20Q40 0 90 30'/><text x='1 2 3' dy=9 rotate='5 9' textLength=50 text-anchor=middle><textPath href='#t' startOffset='5%'>\xD7\xA9\xD7\x9C path</textPath><tspan baseline-shift=sub>\xD8\xA7\xD8\xA8</tspan></text>"
    "<foreignObject width=50 height=30><table><td>cell<svg><text>in</text></svg></table></foreignObject></svg>"};
