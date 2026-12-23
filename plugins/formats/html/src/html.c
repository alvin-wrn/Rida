/* Loose web pages. Everything is in plugins/shared: this one needs no converting. */
#include "flow/flow.h"

const FlowKind flow_kind = {
    "html{line-height:1.45}"
    "img,svg,video{max-width:100%;object-fit:contain}"
    "pre,code{overflow-wrap:break-word}table{max-width:100%}",
    0, NULL};

const RidaFormat *rida_format_entry(uint32_t host_abi) {
    static const RidaFormat f = FLOW_FORMAT("html", "1.0.0");
    return host_abi == RIDA_FORMAT_ABI ? &f : NULL;
}
