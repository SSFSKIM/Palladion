// Decodes each file with each Android decoder component for its type and prints one MD5 per frame (I420, cropped) with its time.
import android.media.*;
import java.nio.ByteBuffer;
import java.security.MessageDigest;
public class Dec {
    static String hex(byte[] b) { StringBuilder s = new StringBuilder(); for (byte x : b) s.append(String.format("%02x", x)); return s.toString(); }
    static String md5(Image im) throws Exception {
        MessageDigest d = MessageDigest.getInstance("MD5"); android.graphics.Rect c = im.getCropRect();
        for (int p = 0; p < 3; p++) {
            Image.Plane pl = im.getPlanes()[p]; ByteBuffer b = pl.getBuffer(); int s = p == 0 ? 1 : 2, w = c.width() / s, h = c.height() / s, ps = pl.getPixelStride(), rs = pl.getRowStride();
            byte[] row = new byte[w * ps], out = new byte[w];
            for (int y = 0; y < h; y++) { b.position((y + c.top / s) * rs + c.left / s * ps); int n = Math.min(row.length, b.remaining()); b.get(row, 0, n); for (int x = 0; x < w; x++) out[x] = row[x * ps]; d.update(out); }
        }
        return hex(d.digest());
    }
    static void run(String file, String comp) throws Exception {
        MediaExtractor ex = new MediaExtractor(); ex.setDataSource(file); MediaFormat f = null;
        for (int i = 0; i < ex.getTrackCount(); i++) if (ex.getTrackFormat(i).getString(MediaFormat.KEY_MIME).startsWith("video/")) { f = ex.getTrackFormat(i); ex.selectTrack(i); break; }
        f.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        MediaCodec c = MediaCodec.createByCodecName(comp); c.configure(f, null, null, 0); c.start();
        MediaCodec.BufferInfo bi = new MediaCodec.BufferInfo(); boolean in = true; int n = 0; long idle = System.currentTimeMillis();
        while (true) {
            if (in) { int i = c.dequeueInputBuffer(5000); if (i >= 0) { int z = ex.readSampleData(c.getInputBuffer(i), 0); if (z < 0) { c.queueInputBuffer(i, 0, 0, 0, MediaCodec.BUFFER_FLAG_END_OF_STREAM); in = false; } else { c.queueInputBuffer(i, 0, z, ex.getSampleTime(), 0); ex.advance(); } } }
            int o = c.dequeueOutputBuffer(bi, 5000);
            if (o >= 0) { idle = System.currentTimeMillis(); if (bi.size > 0) { System.out.println("F " + n++ + " " + bi.presentationTimeUs + " " + md5(c.getOutputImage(o))); } c.releaseOutputBuffer(o, false); if ((bi.flags & MediaCodec.BUFFER_FLAG_END_OF_STREAM) != 0) break; }
            if (System.currentTimeMillis() - idle > 30000) { System.out.println("STUCK after " + n); break; }
        }
        c.stop(); c.release(); ex.release();
    }
    public static void main(String[] a) throws Exception {
        for (MediaCodecInfo i : new MediaCodecList(MediaCodecList.ALL_CODECS).getCodecInfos()) if (!i.isEncoder()) for (String t : i.getSupportedTypes()) if (t.equals("video/hevc") || t.equals("video/av01")) {
            System.out.println("CODEC " + i.getName() + " " + t + " hardware=" + i.isHardwareAccelerated());
            if (i.isAlias()) continue;
            for (String f : a) { boolean av1 = f.contains("av1") || f.contains("svt"); if (av1 != t.equals("video/av01")) continue;
                System.out.println("RUN " + i.getName() + " " + f); try { run(f, i.getName()); } catch (Throwable e) { System.out.println("FAIL " + e); } } }
        System.out.println("END");
        System.exit(0);
    }
}
