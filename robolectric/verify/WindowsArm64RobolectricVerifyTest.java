package org.robolectric.arm64.verify;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.content.Context;
import android.database.Cursor;
import android.database.sqlite.SQLiteDatabase;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.HardwareRenderer;
import android.graphics.ImageDecoder;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.RecordingCanvas;
import android.graphics.RenderNode;
import android.graphics.Typeface;
import android.media.Image;
import android.media.ImageReader;
import android.widget.LinearLayout;
import android.widget.TextView;
import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.util.Locale;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;

@RunWith(RobolectricTestRunner.class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = {35})
public class WindowsArm64RobolectricVerifyTest {

  @Test
  public void testJvmIsNativeWindowsArm64() {
    String arch = System.getProperty("os.arch", "").toLowerCase(Locale.US);
    String os = System.getProperty("os.name", "").toLowerCase(Locale.US);
    assertTrue("Expected Windows OS, got " + os, os.contains("win"));
    assertTrue("Expected aarch64 JVM, got " + arch, arch.equals("aarch64") || arch.equals("arm64"));
  }

  @Test
  public void testNativeCanvasFontsPngAndImageDecoder() throws Exception {
    Bitmap bmp = Bitmap.createBitmap(320, 160, Bitmap.Config.ARGB_8888);
    Canvas canvas = new Canvas(bmp);
    canvas.drawColor(Color.WHITE);

    Paint fillPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    fillPaint.setColor(Color.rgb(0, 120, 212));
    canvas.drawRect(10f, 10f, 310f, 80f, fillPaint);

    Path tri = new Path();
    tri.moveTo(20f, 140f);
    tri.lineTo(80f, 95f);
    tri.lineTo(140f, 140f);
    tri.close();
    fillPaint.setColor(Color.RED);
    canvas.drawPath(tri, fillPaint);

    Paint textPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    textPaint.setColor(Color.WHITE);
    textPaint.setTextSize(24f);
    textPaint.setTypeface(Typeface.DEFAULT_BOLD);
    canvas.drawText("ARM64 Skia ₹100", 24f, 55f, textPaint);

    assertEquals(Color.rgb(0, 120, 212), bmp.getPixel(290, 20));
    assertEquals(Color.RED, bmp.getPixel(80, 130));

    ByteArrayOutputStream pngOut = new ByteArrayOutputStream();
    assertTrue(bmp.compress(Bitmap.CompressFormat.PNG, 100, pngOut));
    byte[] pngBytes = pngOut.toByteArray();
    assertTrue("PNG bytes too small: " + pngBytes.length, pngBytes.length > 500);

    ImageDecoder.Source src = ImageDecoder.createSource(ByteBuffer.wrap(pngBytes));
    Bitmap decoded = ImageDecoder.decodeBitmap(src, (decoder, info, source) -> {
      decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
    });
    assertNotNull(decoded);
    assertEquals(320, decoded.getWidth());
    assertEquals(160, decoded.getHeight());
    assertEquals(Color.RED, decoded.getPixel(80, 130));
  }

  @Test
  public void testHardwareRendererAndRenderNode() {
    int width = 128;
    int height = 128;
    try (ImageReader reader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 2)) {
      RenderNode rootNode = new RenderNode("Arm64Root");
      rootNode.setPosition(0, 0, width, height);
      RecordingCanvas rc = rootNode.beginRecording(width, height);
      Paint p = new Paint();
      p.setColor(Color.GREEN);
      rc.drawRect(0f, 0f, width, height, p);
      rootNode.endRecording();

      HardwareRenderer renderer = new HardwareRenderer();
      try {
        renderer.setSurface(reader.getSurface());
        renderer.setContentRoot(rootNode);
        int syncResult =
            renderer
                .createRenderRequest()
                .setWaitForPresent(true)
                .syncAndDraw();
        assertTrue("Unexpected syncAndDraw result: " + syncResult, syncResult >= 0);

        try (Image image = reader.acquireNextImage()) {
          assertNotNull("Expected rendered Image from HardwareRenderer", image);
          ByteBuffer buf = image.getPlanes()[0].getBuffer();
          int r = buf.get(0) & 0xFF;
          int g = buf.get(1) & 0xFF;
          int b = buf.get(2) & 0xFF;
          int a = buf.get(3) & 0xFF;
          assertEquals(0, r);
          assertEquals(255, g);
          assertEquals(0, b);
          assertEquals(255, a);
        }
      } finally {
        renderer.destroy();
      }
    }
  }

  @Test
  public void testNativeSQLiteCursorWindowAndClose() {
    Context ctx = RuntimeEnvironment.getApplication();
    SQLiteDatabase db = ctx.openOrCreateDatabase("arm64_verify.db", Context.MODE_PRIVATE, null);
    try {
      db.execSQL("CREATE TABLE stocks (symbol TEXT PRIMARY KEY COLLATE UNICODE, price REAL)");
      db.execSQL("INSERT INTO stocks VALUES ('INFOSYS', 1540.50)");
      db.execSQL("INSERT INTO stocks VALUES ('RELIANCE', 2980.25)");

      try (Cursor c = db.rawQuery("SELECT symbol, price FROM stocks ORDER BY symbol ASC", null)) {
        assertEquals(2, c.getCount());
        assertTrue(c.moveToFirst());
        assertEquals("INFOSYS", c.getString(0));
        assertEquals(1540.50, c.getDouble(1), 0.001);
        assertTrue(c.moveToNext());
        assertEquals("RELIANCE", c.getString(0));
      }
    } finally {
      db.close();
    }
  }

  @Test
  @Config(sdk = {35}, qualifiers = "w400dp-h800dp-land-xxhdpi")
  public void testSecondSandboxAndActivityViewRendering() {
    Activity activity = Robolectric.buildActivity(Activity.class).create().start().resume().visible().get();
    LinearLayout layout = new LinearLayout(activity);
    TextView tv = new TextView(activity);
    tv.setText("Hello Second Sandbox on ARM64!");
    tv.setTextColor(Color.BLUE);
    layout.addView(tv);
    activity.setContentView(layout);

    layout.measure(
        android.view.View.MeasureSpec.makeMeasureSpec(400, android.view.View.MeasureSpec.EXACTLY),
        android.view.View.MeasureSpec.makeMeasureSpec(200, android.view.View.MeasureSpec.EXACTLY));
    layout.layout(0, 0, 400, 200);

    Bitmap out = Bitmap.createBitmap(400, 200, Bitmap.Config.ARGB_8888);
    Canvas c = new Canvas(out);
    c.drawColor(Color.WHITE);
    layout.draw(c);
    assertEquals(400, out.getWidth());
  }

  @Test
  @Config(sdk = {34})
  public void testSdk34CompatCanvasAndSQLite() {
    Bitmap bmp = Bitmap.createBitmap(100, 100, Bitmap.Config.ARGB_8888);
    Canvas canvas = new Canvas(bmp);
    Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
    p.setColor(Color.MAGENTA);
    canvas.drawRect(0f, 0f, 100f, 100f, p);
    p.setColor(Color.WHITE);
    p.setTextSize(18f);
    canvas.drawText("SDK 34 OK", 8f, 50f, p);
    assertEquals(Color.MAGENTA, bmp.getPixel(95, 95));

    Context ctx = RuntimeEnvironment.getApplication();
    SQLiteDatabase db = ctx.openOrCreateDatabase("sdk34_test.db", Context.MODE_PRIVATE, null);
    try {
      db.execSQL("CREATE TABLE items (id INTEGER PRIMARY KEY, name TEXT)");
      db.execSQL("INSERT INTO items VALUES (1, 'arm64-sdk34')");
      try (Cursor cur = db.rawQuery("SELECT name FROM items WHERE id = 1", null)) {
        assertTrue(cur.moveToFirst());
        assertEquals("arm64-sdk34", cur.getString(0));
      }
    } finally {
      db.close();
    }
  }
}
