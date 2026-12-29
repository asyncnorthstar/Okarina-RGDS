// Real JNI preparation, synthetic dumps and a disposable installer session.
package dev.okarina.builder;

import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.nio.file.attribute.FileTime;
import java.util.Map;

final class InstallerTest extends Installer {
    private static long id;
    private static final byte[] KEY = {1};
    private static final byte[][] OTHER = {{2}};
    private String events = "";
    private Pending pending;
    private Path change;
    private String fail = "";

    @Override protected void checked(Dump.Prepared dump) {
        if (dump.elf.length == 0) throw new AssertionError("empty ELF");
        events += "checked ";
    }

    @Override protected void refused(Dump.Result result) {
        events += "refused ";
    }

    @Override protected void ask() {
        events += "ask ";
    }

    @Override protected Session stage(Dump.Prepared dump) throws IOException {
        events += "stage ";
        if (change != null) Files.write(change, new byte[0]);
        if (fail.equals("stage")) throw new IOException("write failed");
        return new Session() {
            @Override public int id() { return 7; }

            @Override public void commit() throws IOException {
                events += "commit ";
                if (fail.equals("commit")) throw new IOException("commit failed");
            }

            @Override public void abandon() {
                events += "abandon ";
            }
        };
    }

    @Override protected void uninstall(Pending session) throws IOException {
        events += "uninstall ";
        if (fail.equals("uninstall")) throw new IOException("dialog failed");
        pending = session;
    }

    private void start(Path rom, String cmd, byte[][] signers) throws Exception {
        final Map<String, String> x = Map.of("request", Long.toString(++id), "cmd", cmd, "rom", rom.toString());
        final Path work = rom.resolveSibling("work");
        try {
            run(BuildRequest.parse(x::get), InstallDecision.decide(KEY, signers), work.toFile());
        } catch (IOException e) {
            events += "error ";
        }
        if (Files.exists(work.resolve("code.elf"))) throw new AssertionError("ELF left behind");
    }

    private void expect(String expected) {
        if (!events.trim().equals(expected)) throw new AssertionError("expected " + expected + ", got " + events);
        events = "";
    }

    private static void sourceChanges(Path dir, Pem key) throws Exception {
        final Path rom = dir.resolve("changing.cci");
        final byte[] template = Files.readAllBytes(dir.resolve("template.apk"));
        final byte[] good = Files.readAllBytes(dir.resolve("aqee.cci"));
        final byte[] bad = Files.readAllBytes(dir.resolve("badmerkle.cci"));
        if (good.length != bad.length) throw new AssertionError("fixture sizes differ");
        for (boolean afterPlan : new boolean[] {false, true}) {
            for (boolean replace : new boolean[] {false, true}) {
                Files.write(rom, good);
                final FileTime stamp = Files.getLastModifiedTime(rom);
                final Dump.Prepared dump = Dump.prepare(rom.toString(), dir.resolve("work").toFile(), ++id);
                if (!dump.result.ok()) throw new AssertionError("fixture refused");
                final V2Signer signer = new V2Signer(key.key, key.cert);
                final GameApk plan = afterPlan ? Dump.plan(template, GameApk.TEMPLATE_PACKAGE,
                        BuildRequest.settings(null), rom.toString(), dump, signer) : null;
                final Path target = replace ? dir.resolve("replacement.cci") : rom;
                Files.write(target, bad);
                Files.setLastModifiedTime(target, stamp);
                if (replace) Files.move(target, rom, StandardCopyOption.REPLACE_EXISTING);
                try {
                    if (afterPlan) plan.write(OutputStream.nullOutputStream());
                    else Dump.plan(template, GameApk.TEMPLATE_PACKAGE, BuildRequest.settings(null),
                            rom.toString(), dump, signer);
                    throw new AssertionError("changed dump accepted");
                } catch (ApkException expected) {
                    if (!expected.getMessage().contains("changed") && !expected.getMessage().contains("verified"))
                        throw expected;
                }
            }
        }
    }

    public static void main(String[] args) throws Exception {
        final Path dir = Path.of(args[0]), good = dir.resolve("aqee.cci"), copy = dir.resolve("selected.cci");
        sourceChanges(dir, new Pem(Path.of(args[1])));
        final InstallerTest t = new InstallerTest();
        Files.write(dir.resolve("empty.cci"), new byte[0]);
        Files.write(dir.resolve("short.cci"), java.util.Arrays.copyOf(Files.readAllBytes(good), 512));
        for (String cmd : new String[] {"build", "reinstall"}) {
            t.start(dir.resolve("missing.cci"), cmd, OTHER);
            t.expect("refused");
            for (String name : new String[] {"empty", "short", "foreign", "otherbuild", "encrypted", "badmerkle"}) {
                t.start(dir.resolve(name + ".cci"), cmd, OTHER);
                t.expect("refused");
            }
        }
        t.start(good, "build", null);
        t.expect("checked stage commit");
        t.start(good, "build", new byte[][] {KEY});
        t.expect("checked stage commit");

        Files.copy(good, copy);
        t.start(copy, "build", OTHER);
        t.expect("checked ask");
        Files.write(copy, new byte[0]);
        t.start(copy, "reinstall", OTHER);
        t.expect("refused");
        Files.write(copy, Files.readAllBytes(good));
        t.change = copy;
        t.start(copy, "reinstall", OTHER);
        t.expect("checked stage abandon error");
        Files.write(copy, Files.readAllBytes(good));
        t.start(copy, "build", null);
        t.expect("checked stage abandon error");
        t.change = null;
        t.start(good, "reinstall", OTHER);
        t.pending.cancel();
        t.expect("checked stage uninstall abandon");
        Files.write(copy, Files.readAllBytes(good));
        t.start(copy, "reinstall", OTHER);
        Files.delete(copy);
        t.pending.install();
        t.expect("checked stage uninstall commit");

        t.fail = "stage";
        t.start(good, "reinstall", OTHER);
        t.expect("checked stage error");
        t.fail = "uninstall";
        t.start(good, "reinstall", OTHER);
        t.expect("checked stage uninstall abandon error");
        t.fail = "commit";
        t.start(good, "build", null);
        t.expect("checked stage commit abandon error");
        System.out.println("PASS installer");
    }
}
