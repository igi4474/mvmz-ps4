// Dev tool: evaluates JS files in order in one QuickJS context (console.log available), then
// runs pending jobs. Exit 1 if any file threw.
#include "host/jshost.h"

int main(int argc, char **argv)
{
    JSRuntime *rt = mvmz_js_new_runtime();
    JSContext *ctx = mvmz_js_new_context(rt);
    int rc = 0;
    for (int i = 1; i < argc; i++)
        if (mvmz_js_eval_file(ctx, argv[i]) != 0)
            rc = 1;
    if (mvmz_js_run_jobs(rt) < 0)
        rc = 1;
    return rc;
}
