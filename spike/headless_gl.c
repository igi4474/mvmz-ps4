// PC tool: one game through the headless scenario, rendered with the WebGL binding (offscreen EGL).
//   headless_gl <game dir> <harness dir> [screenshot dir] [max frames]
#include <stdio.h>
#include <stdlib.h>

#include "gl/glctx.h"
#include "spike/headless.h"
#include "spike/render.h"

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <game dir> <harness dir> [screenshot dir] [max frames]\n", argv[0]);
        return 2;
    }
    MvmzGlConfig cfg = {1920, 1080, 0};
    if (mvmz_gl_create(&cfg) != 0)
        return 1;
    headless_set_renderer(render_renderer(argc > 3 && argv[3][0] ? argv[3] : NULL));
    int rc = headless_run(argv[1], argv[2], argc > 4 ? atoi(argv[4]) : 0);
    mvmz_gl_destroy();
    return rc;
}
