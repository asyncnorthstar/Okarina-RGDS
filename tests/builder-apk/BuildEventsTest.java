package dev.okarina.builder;

import java.util.ArrayDeque;
import java.util.List;

// Model the main thread's posted callbacks explicitly, including ones left on a destroyed screen.
final class BuildEventsTest {
    private static final Flow.Env ENV = new Flow.Env(true, List.of("test.cci"), true, Flow.NEED_BYTES, false);
    private final Flow flow = new Flow();
    private final ArrayDeque<Runnable> queue = new ArrayDeque<>();
    private final BuildEvents events = new BuildEvents(queue::add);
    private int starts;

    private final class Screen implements BuildEvents.Screen {
        int reports;
        BuildEvents.Event last;

        @Override public void report(BuildEvents.Event event) {
            reports++;
            last = event;
            act(flow.report(event.name, event.detail));
        }

        void resume() {
            events.attach(this);
            act(flow.refresh(ENV));
        }
    }

    private void act(Flow.Action action) {
        if (action == Flow.Action.START_BUILD) events.begin(++starts);
        else check(action == Flow.Action.NONE);
    }

    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private void drain() {
        while (!queue.isEmpty()) queue.remove().run();
    }

    private Screen start() {
        Screen screen = new Screen();
        screen.resume();
        act(flow.build());
        check(starts == 1 && flow.busy());
        return screen;
    }

    private void completion(String name, String detail, Flow.Screen expected, boolean queued) {
        Screen old = start();
        events.publish(1, "BUILDING", "progress");
        if (!queued) events.detach(old);
        events.publish(1, name, detail);
        events.rejected("duplicate");
        if (queued) events.detach(old);
        Screen replacement = new Screen();
        replacement.resume();
        check(flow.screen() == expected && !flow.busy());
        check(replacement.last.job == 1 && replacement.last.sequence == 2);
        check(replacement.last.name.equals(name) && replacement.last.detail.equals(detail));
        if (expected == Flow.Screen.REFUSED)
            check(flow.kind().equals("format") && flow.detail().equals("bad header"));
        if (expected == Flow.Screen.FAILED) check(flow.detail().equals(detail));

        drain();
        replacement.resume();
        events.detach(replacement);
        Screen third = new Screen();
        third.resume();
        check(old.reports == 0 && replacement.reports == 1 && third.reports == 0);
        check(flow.screen() == expected && starts == 1);
        act(flow.back());
        check(flow.screen() == Flow.Screen.READY);
    }

    private void progress() {
        Screen old = start();
        events.publish(1, "CHECKING", "dump");
        events.detach(old);
        events.publish(1, "BUILDING", "writing");
        Screen next = new Screen();
        next.resume();
        events.detach(old);
        drain();
        check(next.reports == 1 && next.last.detail.equals("writing"));
        check(flow.screen() == Flow.Screen.BUILDING && starts == 1);
        events.publish(1, "SESSION", "written");
        events.publish(1, "WAITING_FOR_USER", "uninstall");
        drain();
        check(next.reports == 2 && flow.screen() == Flow.Screen.UNINSTALLING);
        events.detach(next);
        events.publish(1, "WAITING_FOR_USER", "install");
        next.resume();
        check(flow.screen() == Flow.Screen.WAITING && starts == 1);
        events.publish(1, "INSTALLED", "game");
        drain();
        check(flow.screen() == Flow.Screen.DONE && next.reports == 4 && starts == 1);
    }

    private void staleJob() {
        Screen screen = start();
        events.publish(1, "FAILED", "old failure");
        events.begin(2);
        events.publish(2, "BUILDING", "new job");
        check(!BuildEvents.acceptsInstall(1, 2));
        check(!BuildEvents.acceptsInstall(1, 0));
        check(!BuildEvents.acceptsInstall(0, 0));
        check(BuildEvents.acceptsInstall(2, 2));
        events.publish(1, "REFUSED", "old job");
        drain();
        check(screen.reports == 1 && screen.last.job == 2 && screen.last.sequence == 1);
        check(flow.screen() == Flow.Screen.BUILDING);
        events.rejected("busy");
        drain();
        check(flow.screen() == Flow.Screen.FAILED && flow.detail().equals("busy"));
    }

    public static void main(String[] args) {
        for (boolean queued : new boolean[]{true, false}) {
            new BuildEventsTest().completion("REFUSED", "format bad header", Flow.Screen.REFUSED, queued);
            new BuildEventsTest().completion("FAILED", "write failed", Flow.Screen.FAILED, queued);
            new BuildEventsTest().completion("INSTALLED", "game", Flow.Screen.DONE, queued);
            new BuildEventsTest().completion("CANCELLED", "install", Flow.Screen.CANCELLED, queued);
        }
        new BuildEventsTest().progress();
        new BuildEventsTest().staleJob();
        System.out.println("PASS build events");
    }
}
