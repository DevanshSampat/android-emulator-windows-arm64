package org.robolectric.nativeruntime;

/**
 * Placeholder target used by robolectric_jni_shim.dll when an Android 17 HostRuntime
 * registration looks up a class, field, or callback method that does not exist in an
 * older Android SDK jar under test.
 */
public final class WindowsArm64ShimDummy {
  public long dummyLongField;
  public int dummyIntField;
  public float dummyFloatField;
  public double dummyDoubleField;
  public boolean dummyBoolField;
  public Object dummyObjField;

  public static long dummyStaticLongField;
  public static int dummyStaticIntField;
  public static boolean dummyStaticBoolField;
  public static Object dummyStaticObjField;

  public void dummyMethod() {}

  public static void dummyStaticMethod() {}
}
