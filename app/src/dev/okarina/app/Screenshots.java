package dev.okarina.app;

import java.io.File;
import java.io.IOException;
import java.nio.file.FileAlreadyExistsException;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.StandardCopyOption;
import java.util.function.Consumer;
import java.util.regex.Pattern;

final class Screenshots {
    private static final Pattern NAME = Pattern.compile("okarina-[0-9]{8}-[0-9]{6}\\.png");

    // Each volume has its own private runtime directory. Keep the originals and mark
    // individual copies so deleting a public picture does not bring it back on launch.
    static synchronized void export(File files, File folder, Consumer<String> scan) throws IOException {
        File source = new File(files, "screenshots");
        if (!Files.isDirectory(source.toPath(), LinkOption.NOFOLLOW_LINKS)) return;
        File[] pictures = source.listFiles();
        if (pictures == null) throw new IOException("Cannot read " + source);
        File target = new File(folder, "screenshots");
        for (File picture : pictures) {
            String name = picture.getName();
            if (!NAME.matcher(name).matches()
                    || !Files.isRegularFile(picture.toPath(), LinkOption.NOFOLLOW_LINKS)) continue;
            File marker = new File(source, name + ".exported");
            if (marker.exists()) continue;
            if (!target.mkdirs() && !Files.isDirectory(target.toPath(), LinkOption.NOFOLLOW_LINKS))
                throw new IOException("Cannot open " + target);
            File part = File.createTempFile(".okarina-", ".part", target);
            try {
                Files.copy(picture.toPath(), part.toPath(), StandardCopyOption.REPLACE_EXISTING);
                File out = new File(target, name);
                for (int i = 1; ; ++i) {
                    try {
                        Files.move(part.toPath(), out.toPath());
                        break;
                    } catch (FileAlreadyExistsException e) {
                        out = new File(target, name.substring(0, name.length() - 4) + "-" + i + ".png");
                    }
                }
                marker.createNewFile();
                scan.accept(out.getPath());
            } finally {
                Files.deleteIfExists(part.toPath());
            }
        }
    }
}
