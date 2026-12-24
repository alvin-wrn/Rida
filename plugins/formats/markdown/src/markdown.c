/* Markdown files: turned into a page, and shown as any other. */
#include "markdown.h"

const FlowKind flow_kind = {
    "html{line-height:1.55}body{margin:0}"
    "h1,h2,h3,h4,h5,h6{line-height:1.25;margin:1.5em 0 .6em}h1{font-size:1.9em}h2{font-size:1.45em}h3{font-size:1.2em}h4,h5,h6{font-size:1em}"
    "p,ul,ol,pre,table,blockquote{margin:.8em 0}ul,ol{padding-left:1.8em}li{margin:.25em 0}li>ul,li>ol{margin:.25em 0}"
    "img,svg,video{max-width:100%;object-fit:contain}"
    "pre,code{font-family:Consolas,monospace;font-size:.92em;overflow-wrap:break-word}"
    "pre{white-space:pre-wrap;padding:.9em 1.1em;border-radius:8px;background:#80808020}"
    "code{padding:.1em .3em;border-radius:4px;background:#80808020}pre code{font-size:1em;background:none;padding:0}"
    "blockquote{margin-left:0;margin-right:0;padding:.1em 1.1em;border-radius:8px;background:#80808018}blockquote.alert{background:#C37B5228}"
    "table{border-collapse:collapse;max-width:100%}th,td{padding:.4em .8em;vertical-align:top}"
    "th{text-align:left;background:#80808028}tbody tr:nth-child(even){background:#80808012}"
    "math[display=block]{margin:1em 0}"
    "a.doubt{color:#C37B52;margin-left:.2em;text-decoration:none}a.doubt svg{width:.95em;height:.95em;vertical-align:-.1em;fill:none;stroke:currentColor;stroke-width:1.8}p.doubt{text-align:center;margin:-.6em 0 1em}"
    "hr{border:none;height:1.5em}li.task{list-style:none}li.task>.box{margin-left:-1.4em}"
    "sup.note{font-size:.75em}sup.note a{text-decoration:none}.notes{font-size:.9em}",
    1, md_convert};

const RidaFormat *rida_format_entry(uint32_t host_abi) {
    static const RidaFormat f = FLOW_FORMAT("markdown", "1.0.0");
    return host_abi == RIDA_FORMAT_ABI ? &f : NULL;
}
