#include "util/save_report.h"

void save_report_promise(save_report_t* r) {
    r->promised = true;
}

bool save_report_ended(save_report_t* r, bool ok) {
    bool show = !ok && (r->promised || !r->failing);
    r->promised = false;
    r->failing = !ok;
    return show;
}
