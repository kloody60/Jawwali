/* jawwali-aac.dll: turns the iPhone's AAC sound into plain samples for Jawwali. Built on the Fraunhofer FDK AAC library
   (licenses/fdk-aac.txt). It is a library of Jawwali itself and has nothing to do with the GPL program that receives AirPlay. */
#include <windows.h>
#include <stdint.h>
#include <fdk-aac/aacdecoder_lib.h>
static HANDLE_AACDECODER aac = NULL; static int now = 0;
__declspec(dllexport) void jw_aac_close(void) { if (aac) aacDecoder_Close(aac); aac = NULL; now = 0; }
/* ct 8 = AAC-ELD (screen mirroring), 4 = AAC-LC, both 44100 stereo. Returns bytes written to out: 16-bit stereo, or 0. */
__declspec(dllexport) int jw_aac(int ct, const uint8_t *in, int n, int16_t *out, int out_bytes) {
    static UCHAR eld[] = { 0xF8, 0xE8, 0x50, 0x00 }, lc[] = { 0x12, 0x10 };
    UCHAR *conf = ct == 8 ? eld : lc, *p = (UCHAR *) in; UINT size = ct == 8 ? sizeof(eld) : sizeof(lc), len = n, left = n;
    if ((ct != 8 && ct != 4) || n <= 0) return 0;
    if (now != ct) {
        jw_aac_close(); aac = aacDecoder_Open(TT_MP4_RAW, 1); if (!aac) return 0;
        if (aacDecoder_ConfigRaw(aac, &conf, &size) != AAC_DEC_OK) { jw_aac_close(); return 0; }
        now = ct;
    }
    if (aacDecoder_Fill(aac, &p, &len, &left) != AAC_DEC_OK || aacDecoder_DecodeFrame(aac, out, out_bytes / 2, 0) != AAC_DEC_OK) return 0;
    CStreamInfo *i = aacDecoder_GetStreamInfo(aac);
    return i && i->numChannels == 2 ? i->frameSize * 4 : 0;
}
