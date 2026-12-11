// Writes the API tests' audio fixture: an Ogg Vorbis tone, stereo, 44100 Hz, 1 s, 440 Hz on the
// left channel and 660 Hz on the right, at 0.5 amplitude. Built by hand against the libvorbis
// sources fetched by scripts/fetch-deps.sh (see tests/tools/make-tone.sh); the output is kept in
// tests/api/fixture/audio/tone.ogg.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <vorbis/vorbisenc.h>

static void write_page(FILE *f, ogg_page *og)
{
    fwrite(og->header, 1, og->header_len, f);
    fwrite(og->body, 1, og->body_len, f);
}

int main(int argc, char **argv)
{
    const int rate = 44100, frames = 44100;
    FILE *f = fopen(argc > 1 ? argv[1] : "tone.ogg", "wb");
    if (!f)
        return 1;
    vorbis_info vi;
    vorbis_comment vc;
    vorbis_dsp_state vd;
    vorbis_block vb;
    ogg_stream_state os;
    ogg_page og;
    ogg_packet op, hc, hcc;
    vorbis_info_init(&vi);
    if (vorbis_encode_init_vbr(&vi, 2, rate, 0.3f))
        return 1;
    vorbis_comment_init(&vc);
    vorbis_analysis_init(&vd, &vi);
    vorbis_block_init(&vd, &vb);
    ogg_stream_init(&os, 1);
    vorbis_analysis_headerout(&vd, &vc, &op, &hc, &hcc);
    ogg_stream_packetin(&os, &op);
    ogg_stream_packetin(&os, &hc);
    ogg_stream_packetin(&os, &hcc);
    while (ogg_stream_flush(&os, &og))
        write_page(f, &og);
    int done = 0, eos = 0;
    while (!eos) {
        if (done < frames) {
            int n = frames - done > 1024 ? 1024 : frames - done;
            float **buf = vorbis_analysis_buffer(&vd, n);
            for (int i = 0; i < n; i++) {
                double t = (double)(done + i) / rate;
                buf[0][i] = (float)(0.5 * sin(2 * M_PI * 440 * t));
                buf[1][i] = (float)(0.5 * sin(2 * M_PI * 660 * t));
            }
            vorbis_analysis_wrote(&vd, n);
            done += n;
        } else {
            vorbis_analysis_wrote(&vd, 0);
        }
        while (vorbis_analysis_blockout(&vd, &vb) == 1) {
            vorbis_analysis(&vb, NULL);
            vorbis_bitrate_addblock(&vb);
            while (vorbis_bitrate_flushpacket(&vd, &op)) {
                ogg_stream_packetin(&os, &op);
                while (!eos && ogg_stream_pageout(&os, &og)) {
                    write_page(f, &og);
                    eos = ogg_page_eos(&og);
                }
            }
        }
    }
    ogg_stream_clear(&os);
    vorbis_block_clear(&vb);
    vorbis_dsp_clear(&vd);
    vorbis_comment_clear(&vc);
    vorbis_info_clear(&vi);
    fclose(f);
    return 0;
}
