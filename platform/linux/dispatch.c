// Event queue and lng_post_to_main. Delivery happens only from an idle source at the loop top
// (rules D1-D4): never inside a lng_* call, never re-entering the handler.
#include "internal.h"

#include <string.h>

typedef struct {
    LngEvent event;
    uint8_t *text; /* owns the event's text fields */
} QueuedEvent;

typedef struct {
    LngTaskFn task;
    void *user;
} QueuedTask;

static GMutex lock; /* guards everything below; tasks arrive from any thread */
static GQueue events = G_QUEUE_INIT, tasks = G_QUEUE_INIT;
static guint idle_id;
static int stopped, delivering;
static LngEventFn handler;
static void *handler_user;

static const uint8_t EMPTY[1];

static gboolean drain(gpointer unused);

static void schedule_locked(void) {
    if (!idle_id) idle_id = g_idle_add_full(G_PRIORITY_DEFAULT, drain, NULL, NULL);
}

static void copy_text(uint8_t **cursor, const uint8_t **field, size_t len) {
    if (len == 0) { *field = EMPTY; return; }
    memcpy(*cursor, *field, len);
    *field = *cursor;
    *cursor += len;
}

void lng__queue_event(const LngEvent *event) {
    if (lng__state() == LNG_ST_STOPPED) return; /* S4: events after shutdown are discarded */
    QueuedEvent *queued = g_new0(QueuedEvent, 1);
    queued->event = *event;
    LngEvent *copy = &queued->event;
    queued->text = g_malloc(copy->uri_len + copy->origin_len + copy->method_len + copy->data_len + 1);
    uint8_t *cursor = queued->text;
    copy_text(&cursor, &copy->uri, copy->uri_len);
    copy_text(&cursor, &copy->origin, copy->origin_len);
    copy_text(&cursor, &copy->method, copy->method_len);
    copy_text(&cursor, &copy->data, copy->data_len);
    g_mutex_lock(&lock);
    g_queue_push_tail(&events, queued);
    schedule_locked();
    g_mutex_unlock(&lock);
}

static void free_event(gpointer data) {
    QueuedEvent *queued = data;
    g_free(queued->text);
    g_free(queued);
}

static gboolean drain(gpointer unused) {
    (void)unused;
    g_mutex_lock(&lock);
    if (stopped || delivering) { /* shutdown in progress, or a nested main loop */
        idle_id = 0;
        g_mutex_unlock(&lock);
        return G_SOURCE_REMOVE;
    }
    delivering = 1;
    guint ready = g_queue_get_length(&events); /* D3: tasks wait behind these, not newer ones */
    g_mutex_unlock(&lock);

    for (guint i = 0; i < ready; i++) {
        g_mutex_lock(&lock);
        QueuedEvent *queued = g_queue_pop_head(&events);
        g_mutex_unlock(&lock);
        lng__running_kind = (sig_atomic_t)queued->event.kind;
        if (handler) handler(&queued->event, handler_user);
        lng__running_kind = 0;
        free_event(queued);
    }

    g_mutex_lock(&lock);
    GQueue due = tasks;
    g_queue_init(&tasks);
    g_mutex_unlock(&lock);
    for (QueuedTask *item; (item = g_queue_pop_head(&due));) {
        lng__running_kind = LNG_RUNNING_TASK;
        item->task(item->user, 0);
        lng__running_kind = 0;
        g_free(item);
    }

    g_mutex_lock(&lock);
    delivering = 0;
    gboolean more = !stopped && (events.length || tasks.length);
    if (!more) idle_id = 0;
    g_mutex_unlock(&lock);
    return more ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

int32_t lng_post_to_main(LngTaskFn task, void *user) {
    if (!task) return lng__fail(LNG_E_INVALID, "task is NULL");
    g_mutex_lock(&lock);
    int32_t rc = stopped ? lng__fail(LNG_E_STOPPED, "long-platform is shut down")
                 : lng__state() == LNG_ST_NEW ? lng__fail(LNG_E_STATE, "lng_init has not run")
                                              : LNG_OK;
    if (rc == LNG_OK) {
        QueuedTask *item = g_new(QueuedTask, 1);
        *item = (QueuedTask){task, user};
        g_queue_push_tail(&tasks, item);
        schedule_locked();
    }
    g_mutex_unlock(&lock);
    return rc;
}

void lng__dispatch_start(LngEventFn event_handler, void *user) {
    handler = event_handler;
    handler_user = user;
}

void lng__dispatch_set_stopped(void) {
    g_mutex_lock(&lock);
    stopped = 1;
    g_mutex_unlock(&lock);
}

void lng__dispatch_stop(void) {
    g_mutex_lock(&lock);
    stopped = 1;
    GQueue due = tasks;
    g_queue_init(&tasks);
    if (idle_id) g_source_remove(idle_id);
    idle_id = 0;
    g_queue_clear_full(&events, free_event);
    g_mutex_unlock(&lock);
    for (QueuedTask *item; (item = g_queue_pop_head(&due));) {
        item->task(item->user, 1); /* S5 */
        g_free(item);
    }
    handler = NULL; /* S6 */
    handler_user = NULL;
}
