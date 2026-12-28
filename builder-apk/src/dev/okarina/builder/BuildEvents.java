package dev.okarina.builder;

import java.util.concurrent.Executor;

/** The process's Flow outlives its screen. Only the UI thread attaches, detaches and
 * consumes events. A worker can publish while the UI thread is between screens. */
public final class BuildEvents {
    public interface Screen {
        void report(Event event);
    }

    public static final class Event {
        public final long job, sequence;
        public final String name, detail;

        private Event(long job, long sequence, String name, String detail) {
            this.job = job;
            this.sequence = sequence;
            this.name = name;
            this.detail = detail;
        }
    }

    private final Executor ui;
    private Screen screen;
    private Event pending;
    private long job, sequence;

    public BuildEvents(Executor ui) {
        this.ui = ui;
    }

    /** Only the normal install that is still awaiting a result can finish its job. */
    public static boolean acceptsInstall(long callback, long outstanding) {
        return callback > 0 && callback == outstanding;
    }

    /** Invalidate queued work even before the next build's first progress report. */
    public synchronized void begin(long request) {
        job = request;
        sequence = 0;
        pending = null;
    }

    /** Consume before Flow.refresh checks whether the previous screen was busy. */
    public void attach(Screen next) {
        final Event event;
        synchronized (this) {
            screen = next;
            event = pending;
            pending = null;
        }
        if (event != null) next.report(event);
    }

    public synchronized void detach(Screen old) {
        if (screen == old) screen = null;
    }

    /** Leave Building after a rejected button press without losing a queued result. */
    public synchronized void rejected(String reason) {
        if (pending == null) publish(job, "FAILED", reason);
    }

    public void publish(long request, String name, String detail) {
        final Screen target;
        final Event event;
        synchronized (this) {
            if (request < job) return;
            // A status intent can be the first report after a process restart.
            if (request > job) begin(request);
            pending = event = new Event(job, ++sequence, name, detail);
            target = screen;
        }
        if (target != null) ui.execute(() -> deliver(target, event));
    }

    private void deliver(Screen target, Event event) {
        synchronized (this) {
            if (screen != target || pending == null
                    || pending.job != event.job || pending.sequence != event.sequence) return;
            pending = null;
        }
        target.report(event);
    }
}
