package dev.okarina.app;

import android.content.ContentResolver;
import android.net.Uri;
import android.os.CancellationSignal;
import android.os.OperationCanceledException;
import java.io.File;
import java.io.IOException;

public final class RomSourceTest {
    private static String unexpected(int fd) {
        throw new AssertionError("unexpected native call for descriptor " + fd);
    }

    private interface Read { void run() throws IOException; }

    private static void rejected(ContentResolver resolver, Class<? extends Exception> error, Read read)
            throws IOException {
        try {
            read.run();
            throw new AssertionError("expected " + error.getName());
        } catch (IOException | RuntimeException e) {
            if (!error.isInstance(e)) throw e;
            assert resolver.cursor == null || resolver.cursor.closed;
            assert resolver.descriptor == null || resolver.descriptor.closed;
        }
    }

    public static void main(String[] args) throws IOException {
        File file = new File("folder", "game.cci");
        RomSource local = new RomSource(file);
        assert local.file.equals(file) && local.name.equals(file.getName()) && local.identification == null;
        assert local.read(null, new CancellationSignal(), (path, fd) -> {
            assert fd == -1;
            return path;
        }).equals(file.getPath());

        ContentResolver resolver = new ContentResolver();
        Uri uri = Uri.parse("content://documents/item/42");
        CancellationSignal cancel = new CancellationSignal();
        resolver.name = "Game.3DS";
        RomSource picked = RomSource.inspect(resolver, uri, cancel, fd -> {
            assert fd == 1 && !resolver.descriptor.closed;
            return "EUR";
        });
        assert picked.file == null && picked.name.equals("Game.3DS") && picked.identification.equals("EUR");
        Launcher launcher = new Launcher(new Main());
        assert launcher.matchesSelection(picked, "EUR") && !launcher.matchesSelection(picked, "USA");
        assert resolver.cursor.closed && resolver.descriptor.closed;

        // The check and the import must not share a stale descriptor number.
        String result = picked.read(resolver, cancel, (path, fd) -> {
            assert path == null && fd == 2 && !resolver.descriptor.closed;
            return "ok";
        });
        assert result.equals("ok") && resolver.cursor.closed && resolver.descriptor.closed;
        rejected(resolver, OperationCanceledException.class,
                () -> picked.read(resolver, cancel, (path, fd) -> { throw new OperationCanceledException(); }));
        Read read = () -> picked.read(resolver, cancel, (path, fd) -> unexpected(fd));
        resolver.denied = true;
        rejected(resolver, SecurityException.class, read);
        resolver.denied = false;
        int opens = resolver.opens;
        resolver.name = "other.cci";
        rejected(resolver, IOException.class, read);
        assert resolver.opens == opens : "opened a renamed document";

        for (String name : new String[] {"game.cia", "game.3ds.part"}) {
            resolver.name = name;
            RomSource invalid = RomSource.inspect(resolver, uri, cancel, RomSourceTest::unexpected);
            assert invalid.identification.equals("not_card") && resolver.cursor.closed && resolver.opens == opens;
        }
        Read inspect = () -> RomSource.inspect(resolver, uri, cancel, RomSourceTest::unexpected);
        for (String name : new String[] {null, "", "../game.cci", "bad\0.cci"}) {
            resolver.name = name;
            rejected(resolver, IOException.class, inspect);
        }
        resolver.name = "game.cci";
        rejected(resolver, IOException.class,
                () -> RomSource.inspect(resolver, Uri.parse("file:///game.cci"), cancel, RomSourceTest::unexpected));
        resolver.missing = true;
        rejected(resolver, IOException.class, inspect);
        resolver.missing = false;
        resolver.size = -1; // A provider can return a pipe instead of a seekable file.
        rejected(resolver, IOException.class, inspect);
        cancel.cancel();
        rejected(resolver, OperationCanceledException.class, inspect);
    }
}
