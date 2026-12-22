/* Half a second of 1000 Hz (left) and 2000 Hz (right) as raw AAC-ELD frames, each after its length in two bytes. */
#include <stdio.h>
#include <math.h>
#include <fdk-aac/aacenc_lib.h>
int main(int c, char **v) {
    HANDLE_AACENCODER e; aacEncOpen(&e, 0, 2); aacEncoder_SetParam(e, AACENC_AOT, AOT_ER_AAC_ELD); aacEncoder_SetParam(e, AACENC_SAMPLERATE, 44100); aacEncoder_SetParam(e, AACENC_CHANNELMODE, MODE_2);
    aacEncoder_SetParam(e, AACENC_BITRATE, 96000); aacEncoder_SetParam(e, AACENC_GRANULE_LENGTH, 480); aacEncoder_SetParam(e, AACENC_TRANSMUX, TT_MP4_RAW); aacEncoder_SetParam(e, AACENC_SBR_MODE, 0); if (aacEncEncode(e, 0, 0, 0, 0) != AACENC_OK) return 1;
    AACENC_InfoStruct i; aacEncInfo(e, &i); fprintf(stderr, "frame %d config %02x%02x%02x%02x\n", i.frameLength, i.confBuf[0], i.confBuf[1], i.confBuf[2], i.confBuf[3]); FILE *f = fopen(v[1], "wb");
    for (int n = 0, t = 0; n < 46; n++) {
        INT_PCM in[960]; UCHAR out[2048]; for (int k = 0; k < 480; k++, t++) { in[2 * k] = 9000 * sin(6.2831853 * 1000 * t / 44100); in[2 * k + 1] = 9000 * sin(6.2831853 * 2000 * t / 44100); }
        void *ip = in, *op = out; INT ii = IN_AUDIO_DATA, oi = OUT_BITSTREAM_DATA, is = sizeof in, os = sizeof out, ie = 2, oe = 1; AACENC_BufDesc ib = { 1, &ip, &ii, &is, &ie }, ob = { 1, &op, &oi, &os, &oe }; AACENC_InArgs ia = { 960, 0 }; AACENC_OutArgs oa;
        if (aacEncEncode(e, &ib, &ob, &ia, &oa) != AACENC_OK) return 2; if (oa.numOutBytes) { fputc(oa.numOutBytes & 255, f); fputc(oa.numOutBytes >> 8, f); fwrite(out, 1, oa.numOutBytes, f); }
    }
    return fclose(f);
}
