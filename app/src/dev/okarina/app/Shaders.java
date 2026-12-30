// Vulkan startup and the progress word from app/jni/vulkan_android.cpp.
package dev.okarina.app;

final class Shaders {
    private Shaders() {
    }

    static final int PREPARE = 1, LIVE = 2;

    // Legacy 0 and automatic -1 follow the same default as a fresh install.
    // Preparation needs both the executable and the RomFS, at any resolution.
    static int mode(int choice, boolean hasGame) {
        if (choice < -1 || choice > LIVE)
            throw new IllegalArgumentException("Invalid Vulkan mode " + choice);
        return hasGame && choice != LIVE ? PREPARE : LIVE;
    }

    static final class Progress {
        final int phase, done, total;

        // Only nonnegative values describe a visible preparation screen.
        Progress(long value) {
            total = (int) (value >>> 32);
            done = (int) (value & 0x7fffffffL);
            phase = total == 0 ? 0 : (value & 0x80000000L) == 0 ? 1 : 2;
        }

        String label() {
            return phase == 0 ? "list" : phase == 1 ? "stages" : "pipelines";
        }

        // Per mille of the current phase. Reading the catalogue has no total.
        int step() {
            if (total == 0) return -1;
            return (int) (1000L * Math.min(done, total) / total);
        }
    }

    static String text(String key, boolean de) {
        switch (key) {
            case "title": return de ? "Spiel vorbereiten" : "Preparing the game";
            case "vulkan":
                return de ? "Beim ersten Start bereitet Vulkan die Grafik für dieses Gerät vor. "
                            + "Das kann einige Minuten dauern. Gespeicherte Daten beschleunigen spätere Starts. "
                            + "Lass das Gerät eingeschaltet."
                          : "On first launch Vulkan prepares the graphics for this device. "
                            + "This can take several minutes. Saved graphics data speeds up later starts. "
                            + "Keep the device on.";
            case "stages": return de ? "Shader übersetzen …" : "Compiling shaders …";
            case "pipelines": return de ? "Grafikpipelines erstellen …" : "Building graphics pipelines …";
            case "list": return de ? "Lese die Materialien …" : "Reading the materials …";
            default: throw new IllegalArgumentException(key);
        }
    }
}
