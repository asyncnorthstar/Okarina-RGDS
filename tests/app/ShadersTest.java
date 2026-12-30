// Host test for Vulkan launch modes and the two preparation screens.
package dev.okarina.app;

public final class ShadersTest {
    private static int failures;

    private static void check(boolean ok, String what) {
        if (ok) return;
        System.out.println("FAIL " + what);
        ++failures;
    }

    public static void main(String[] args) {
        for (int choice : new int[] {-1, 0, 1, 2}) {
            check(Shaders.mode(choice, true) == (choice == 2 ? 2 : 1), "game " + choice);
            check(Shaders.mode(choice, false) == 2, "synthetic " + choice);
        }
        for (int choice : new int[] {-2, 3}) {
            try {
                Shaders.mode(choice, true);
                check(false, "accepted invalid mode " + choice);
            } catch (IllegalArgumentException expected) {
                check(expected.getMessage().contains(Integer.toString(choice)), "missing mode");
            }
        }
        Shaders.Progress p = new Shaders.Progress(0);
        check(p.phase == 0 && p.step() < 0 && p.label().equals("list"), "no percentage for catalogue");
        p = new Shaders.Progress(10L << 32);
        check(p.phase == 1 && p.step() == 0 && p.label().equals("stages"), "first stage");
        p = new Shaders.Progress((10L << 32) | 10);
        check(p.step() == 1000 && p.label().equals("stages"), "last stage");
        p = new Shaders.Progress((20L << 32) | 0x80000005L);
        check(p.phase == 2 && p.done == 5 && p.total == 20 && p.step() == 250
              && p.label().equals("pipelines"), "pipeline counters");
        p = new Shaders.Progress((20L << 32) | 0x80000014L);
        check(p.step() == 1000, "complete");
        for (boolean de : new boolean[] {false, true}) {
            for (String k : new String[] {"title", "list", "vulkan", "stages", "pipelines"}) {
                final String t = Shaders.text(k, de);
                check(t != null && !t.isEmpty(), k + " empty");
            }
            check(!Shaders.text("title", de).equals(Shaders.text("title", !de)), "same words");
        }
        boolean threw = false;
        try {
            Shaders.text("nope", false);
        } catch (IllegalArgumentException x) {
            threw = true;
        }
        check(threw, "an unknown key was answered");
        if (failures > 0) System.exit(1);
        System.out.println("PASS shaders");
    }
}
