/*
 * Copyright (c) 2010-2022 Belledonne Communications SARL.
 *
 * This file is part of mediastreamer2
 * (see https://gitlab.linphone.org/BC/public/mediastreamer2).
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Affero General Public License as
 * published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU Affero General Public License for more details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "bctoolbox/defs.h"

#include "mediastreamer2/msticker.h"

#ifndef _WIN32
#include <sys/resource.h>
#include <sys/time.h>
#endif

static const double smooth_coef = 0.9;

#ifndef TICKER_MEASUREMENTS

#define TICKER_MEASUREMENTS 1

#if defined(__ARM_ARCH__)
#if __ARM_ARCH__ < 7
/* as MSTicker load computation requires floating point, we prefer to disable it on ARM processors without FPU*/
#undef TICKER_MEASUREMENTS
#define TICKER_MEASUREMENTS 0
#endif
#endif

#endif

#define TICKER_INTERVAL 10

static void *ms_ticker_run(void *s);
static uint64_t get_cur_time_ms(void *);
static int wait_next_tick(void *, uint64_t virt_ticker_time);
static void remove_tasks_for_filter(MSTicker *ticker, MSFilter *f);

static void ms_ticker_start(MSTicker *s) {
	s->run = TRUE;
	ms_thread_create(&s->thread, NULL, ms_ticker_run, s);
}

static void ms_ticker_init(MSTicker *ticker, const MSTickerParams *params) {
	ms_mutex_init(&ticker->lock, NULL);
	ms_mutex_init(&ticker->cur_time_lock, NULL);
	ticker->execution_list = NULL;
	ticker->task_list = NULL;
	ticker->ticks = 1;
	ticker->time = 0;
	ticker->interval = TICKER_INTERVAL;
	ticker->run = FALSE;
	ticker->get_cur_time_ptr = &get_cur_time_ms;
	ticker->get_cur_time_data = NULL;
	ticker->params.name = ms_strdup(params->name);
	ticker->params.prio = params->prio;
	ticker->params.no_real_time = params->no_real_time;
	ticker->av_load = 0;
	ticker->wait_next_tick = wait_next_tick;
	ticker->wait_next_tick_data = ticker;
	ticker->late_event.lateMs = 0;
	ticker->late_event.time = 0;
	ticker->late_event.current_late_ms = 0;
	ticker->creator_tags = bctbx_create_log_tags_copy();
	ms_ticker_start(ticker);
}

MSTicker *ms_ticker_new(void) {
	MSTickerParams params = {0};
	params.name = "MSTicker";
	params.prio = MS_TICKER_PRIO_NORMAL;
	return ms_ticker_new_with_params(&params);
}

MSTicker *ms_ticker_new_with_params(const MSTickerParams *params) {
	MSTicker *obj = (MSTicker *)ms_new0(MSTicker, 1);
	ms_ticker_init(obj, params);
	return obj;
}

static void ms_ticker_stop(MSTicker *s) {
	ms_mutex_lock(&s->lock);
	s->run = FALSE;
	ms_mutex_unlock(&s->lock);
	if (s->thread) ms_thread_join(s->thread, NULL);
}

void ms_ticker_set_name(MSTicker *s, const char *name) {
	ms_mutex_lock(&s->lock);
	if (s->params.name) ms_free((char *)s->params.name);
	s->params.name = ms_strdup(name);
	ms_mutex_unlock(&s->lock);
}

void ms_ticker_set_priority(MSTicker *ticker, MSTickerPrio prio) {
	ticker->params.prio = prio;
}

static void ms_ticker_uninit(MSTicker *ticker) {
	ms_ticker_stop(ticker);
	ms_free((char *)ticker->params.name);
	if (ticker->creator_tags) {
		bctbx_log_tags_destroy(ticker->creator_tags);
		ticker->creator_tags = NULL;
	}
	ms_mutex_destroy(&ticker->lock);
	ms_mutex_destroy(&ticker->cur_time_lock);
}

void ms_ticker_destroy(MSTicker *ticker) {
	ms_ticker_uninit(ticker);
	ms_free(ticker);
}

static bctbx_list_t *get_sources(bctbx_list_t *filters) {
	bctbx_list_t *sources = NULL;
	MSFilter *f;
	for (; filters != NULL; filters = filters->next) {
		f = (MSFilter *)filters->data;
		if (f->desc->ninputs == 0) {
			sources = bctbx_list_append(sources, f);
		}
	}
	return sources;
}

int ms_ticker_attach(MSTicker *ticker, MSFilter *f) {
	return ms_ticker_attach_multiple(ticker, f, NULL);
}

int ms_ticker_attach_multiple(MSTicker *ticker, MSFilter *f, ...) {
	bctbx_list_t *sources = NULL;
	bctbx_list_t *filters = NULL;
	bctbx_list_t *it;
	bctbx_list_t *total_sources = NULL;
	va_list l;

	va_start(l, f);

	do {
		if (f->ticker == NULL) {
			filters = ms_filter_find_neighbours(f);
			sources = get_sources(filters);
			if (sources == NULL) {
				ms_fatal("No sources found around filter %s", f->desc->name);
				bctbx_list_free(filters);
				break;
			}
			/*run preprocess on each filter: */
			for (it = filters; it != NULL; it = it->next) {
				ms_filter_preprocess((MSFilter *)it->data, ticker);
			}
			bctbx_list_free(filters);
			total_sources = bctbx_list_concat(total_sources, sources);
		} else {
			if (f->ticker == ticker) {
				ms_message("Filter %s is already being scheduled; nothing to do.", f->desc->name);
			} else {
				ms_fatal("MSTicker %p; cannot attach filter %s:%p : it is already being run by ticker %p.", ticker,
				         f->desc->name, f, f->ticker);
			}
		}
	} while ((f = va_arg(l, MSFilter *)) != NULL);
	va_end(l);
	if (total_sources) {
		ms_mutex_lock(&ticker->lock);
		ticker->execution_list = bctbx_list_concat(ticker->execution_list, total_sources);
		ms_mutex_unlock(&ticker->lock);
	}
	return 0;
}

static void call_postprocess(MSFilter *f) {
	ms_filter_postprocess(f);
}

int ms_ticker_detach(MSTicker *ticker, MSFilter *f) {
	bctbx_list_t *sources = NULL;
	bctbx_list_t *filters = NULL;
	bctbx_list_t *it;

	if (f->ticker == NULL) {
		ms_message("Filter %s is not scheduled; nothing to do.", f->desc->name);
		return 0;
	}

	if (f->ticker != ticker) {
		ms_fatal("ms_ticker_detach(): filter %s:%p is currently scheduled by MSTicker %p, but requested to detach from "
		         "MSTicker %p. This is a programming mistake.",
		         f->desc->name, f, f->ticker, ticker);
		return -1;
	}

	ms_mutex_lock(&ticker->lock);
	remove_tasks_for_filter(ticker, f);
	filters = ms_filter_find_neighbours(f);
	sources = get_sources(filters);
	if (sources == NULL) {
		ms_fatal("No sources found around filter %s", f->desc->name);
		bctbx_list_free(filters);
		ms_mutex_unlock(&ticker->lock);
		return -1;
	}

	for (it = sources; it != NULL; it = bctbx_list_next(it)) {
		ticker->execution_list = bctbx_list_remove(ticker->execution_list, it->data);
	}
	/* In case of detach, any suspended graph execution is cancelled.*/
	ticker->retry_at_filter = NULL;
	ticker->tick_suspended = FALSE;
	ms_mutex_unlock(&ticker->lock);
	bctbx_list_for_each(filters, (void (*)(void *))call_postprocess);
	bctbx_list_free(filters);
	bctbx_list_free(sources);
	return 0;
}

static bool_t filter_can_process(MSFilter *f, uint32_t tick) {
	/* look if filters before this one have run */
	int i, j;
	MSQueue *l;
	for (i = 0, j = 0; i < f->desc->ninputs && j < f->n_connected_inputs; i++) {
		l = f->inputs[i];
		if (l != NULL) {
			j++;
			if (l->prev.filter->last_tick != tick) return FALSE;
		}
	}
	return TRUE;
}

static void call_process(MSTicker *s, MSFilter *f) {
	bool_t process_done = FALSE;
	if (f->desc->ninputs == 0 || f->desc->flags & MS_FILTER_IS_PUMP) {
		ms_filter_process(f);
	} else {
		while (ms_filter_inputs_have_data(f)) {
			if (process_done) {
				ms_warning("Re-scheduling filter %s: all data should be consumed in one process call, so fix it.",
				           f->desc->name);
			}
			ms_filter_process(f);
			/* In no-real-time mode, filters are allowed not to consume all data if they declare busy */
			if (f->postponed_task || s->tick_suspended) break;
			process_done = TRUE;
		}
	}
}

static void run_graph(MSFilter *f, MSTicker *s, bctbx_list_t **unschedulable, bool_t force_schedule) {
	int i, j;
	MSQueue *l;
	if (f->last_tick != s->ticks) {
		if (filter_can_process(f, s->ticks) || force_schedule) {
			/* this is a candidate */
			f->last_tick = s->ticks;
			call_process(s, f);
			if (s->tick_suspended) {
				/* A filter has requested the tick to be suspended. Stop go down through this filter graph.
				 * Retry later.
				 */
				s->retry_at_filter = f;
				return;
			}
			/* now recurse to next filters */
			for (i = 0, j = 0; i < f->desc->noutputs && j < f->n_connected_outputs; i++) {
				l = f->outputs[i];
				if (l != NULL) {
					j++;
					run_graph(l->next.filter, s, unschedulable, force_schedule);
				}
			}
		} else {
			/* this filter has not all inputs that have been filled by filters before it. */
			*unschedulable = bctbx_list_prepend(*unschedulable, f);
		}
	}
}

static void run_graphs(MSTicker *s, bctbx_list_t *execution_list, bool_t force_schedule) {
	bctbx_list_t *it;
	bctbx_list_t *unschedulable = NULL;

	if (s->retry_at_filter) {
		MSFilter *retry_at_filter = s->retry_at_filter;
		s->retry_at_filter = NULL;
		run_graph(retry_at_filter, s, &unschedulable, force_schedule);
	}

	for (it = execution_list; it != NULL && !s->tick_suspended; it = it->next) {
		run_graph((MSFilter *)it->data, s, &unschedulable, force_schedule);
	}
	/* filters that are part of a loop haven't been called in process() because one of their input refers to a filter
	 * that could not be scheduled (because they could not be scheduled themselves)... Do you understand ?*/
	/* we resolve this by simply assuming that they must be called anyway
	for the loop to run correctly*/
	/* we just recall run_graphs on them, as if they were source filters */
	if (unschedulable != NULL) {
		run_graphs(s, unschedulable, TRUE);
		bctbx_list_free(unschedulable);
	}
}

static void run_tasks(MSTicker *ticker) {
	bctbx_list_t *elem, *prevelem = NULL;
	for (elem = ticker->task_list; elem != NULL;) {
		MSFilterTask *t = (MSFilterTask *)elem->data;
		ms_filter_task_process(t);
		ms_free(t);
		prevelem = elem;
		elem = elem->next;
		ms_free(prevelem);
	}
	ticker->task_list = NULL;
}

static void remove_tasks_for_filter(MSTicker *ticker, MSFilter *f) {
	bctbx_list_t *elem, *nextelem;
	if (f->postponed_task == 0) return;
	for (elem = ticker->task_list; elem != NULL; elem = nextelem) {
		MSFilterTask *t = (MSFilterTask *)elem->data;
		nextelem = elem->next;
		if (t->f == f) {
			ticker->task_list = bctbx_list_erase_link(ticker->task_list, elem);
			ms_free(t);
			if (--(f->postponed_task) == 0) break;
		}
	}
}

static uint64_t get_cur_time_ms(BCTBX_UNUSED(void *unused)) {
	return ms_get_cur_time_ms();
}

static int set_high_prio(MSTicker *obj) {
	int precision = 2;
	int prio = obj->params.prio;

	if (prio > MS_TICKER_PRIO_NORMAL) {
#ifdef _WIN32
#if defined(MS2_WINDOWS_DESKTOP) && !defined(MS2_WINDOWS_UWP)
		MMRESULT mm;
		TIMECAPS ptc;
		mm = timeGetDevCaps(&ptc, sizeof(ptc));
		if (mm == 0) {
			if (ptc.wPeriodMin < (UINT)precision) ptc.wPeriodMin = precision;
			else precision = ptc.wPeriodMin;
			mm = timeBeginPeriod(ptc.wPeriodMin);
			if (mm != TIMERR_NOERROR) {
				ms_warning("timeBeginPeriod failed.");
			}
			ms_message("win32 timer resolution set to %i ms", ptc.wPeriodMin);
		} else {
			ms_warning("timeGetDevCaps failed.");
		}

		if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST)) {
			ms_warning("SetThreadPriority() failed (%d)\n", (int)GetLastError());
		}
#else
		ms_warning("SetThreadPriority() is not implemented. %s priority left to normal.", obj->params.name);
#endif
#else
		struct sched_param param;
		int policy = SCHED_RR;
		int result = 0;
		char *env_prio_c = NULL;
		int min_prio, max_prio, env_prio;

		memset(&param, 0, sizeof(param));
		if (prio == MS_TICKER_PRIO_REALTIME) policy = SCHED_FIFO;

		min_prio = sched_get_priority_min(policy);
		max_prio = sched_get_priority_max(policy);
		env_prio_c = getenv("MS_TICKER_SCHEDPRIO");

		env_prio = (env_prio_c == NULL) ? max_prio : atoi(env_prio_c);

		env_prio = MAX(MIN(env_prio, max_prio), min_prio);
		ms_message("Priority used: %d", env_prio);

		param.sched_priority = env_prio;
		if ((result = pthread_setschedparam(pthread_self(), policy, &param))) {
			if (result == EPERM) {
				/*
				    The linux kernel has
				    sched_get_priority_max(SCHED_OTHER)=sched_get_priority_max(SCHED_OTHER)=0.
				    As long as we can't use SCHED_RR or SCHED_FIFO, the only way to increase priority of a calling
				   thread is to use setpriority().
				*/
				if (setpriority(PRIO_PROCESS, 0, -19) == -1) {
					ms_message("%s setpriority() failed: %s, nevermind.", obj->params.name, strerror(errno));
				} else {
					ms_message("%s priority increased nearly to maximum (-19).", obj->params.name);
				}
			} else ms_warning("%s: Set pthread_setschedparam failed: %s", obj->params.name, strerror(result));
		} else {
			ms_message("%s priority set to %s and value (%i)", obj->params.name,
			           policy == SCHED_FIFO ? "SCHED_FIFO" : "SCHED_RR", param.sched_priority);
		}
#endif
	} else ms_message("%s priority left to normal.", obj->params.name);
	return precision;
}

#ifndef _MSC_VER
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#endif // _MSC_VER
static void unset_high_prio(int precision) {
#ifdef _WIN32
#if defined(MS2_WINDOWS_DESKTOP) && !defined(MS2_WINDOWS_UWP)
	if (!SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL)) {
		ms_warning("SetThreadPriority() failed (%d)\n", (int)GetLastError());
	}
	timeEndPeriod(precision);
#endif
#endif
}
#ifndef _MSC_VER
#pragma GCC diagnostic pop
#endif // _MSC_VER

static int wait_next_tick(void *data, BCTBX_UNUSED(uint64_t virt_ticker_time)) {
	MSTicker *s = (MSTicker *)data;
	uint64_t realtime;
	int64_t diff;
	int late;
	bool_t has_slept = FALSE;

	while (1) {
		ms_mutex_lock(&s->cur_time_lock);
		realtime = s->get_cur_time_ptr(s->get_cur_time_data) - s->orig;
		ms_mutex_unlock(&s->cur_time_lock);

		diff = s->time - realtime;
		if (diff > 0) {
			/* sleep until next tick */
			bctbx_sleep_ms((int)diff < 10 ? (int)diff : 10);
			has_slept = TRUE;
		} else {
			late = (int)-diff;
			break; /*exit the while loop */
		}
	}
	if (late > 100 && has_slept) {
		ms_warning("%s: late wakeup by %i ms", s->params.name, late);
	}
	return late;
}

static void ms_ticker_snooze(MSTicker *s) {
	(void)s;
	bctbx_sleep_ms(10);
}

/*the ticker thread function that executes the filters */
void *ms_ticker_run(void *arg) {
	MSTicker *s = (MSTicker *)arg;
	int last_late = 0;
	int precision = 2;
	int late = 0;
	int max_late = 0;
	uint64_t late_time_checkpoint = 0;

	if (s->creator_tags) {
		bctbx_paste_log_tags(s->creator_tags);
		bctbx_log_tags_destroy(s->creator_tags);
		s->creator_tags = NULL;
	}

	ms_mutex_lock(&s->lock);
	bctbx_set_self_thread_name(s->params.name);

	if (!s->params.no_real_time) precision = set_high_prio(s);
	s->thread_id = ms_thread_self();
	s->ticks = 1;
	ms_mutex_lock(&s->cur_time_lock);
	s->orig = s->get_cur_time_ptr(s->get_cur_time_data);
	ms_mutex_unlock(&s->cur_time_lock);

	while (s->run) {
		uint64_t late_tick_time = 0, current_time;

		if (s->tick_suspended) {
			/* Last tick was suspended. Snooze and retry it. */
			ms_mutex_unlock(&s->lock);
			ms_ticker_snooze(s);
			s->tick_suspended = FALSE;
			ms_mutex_lock(&s->lock);
		} else s->ticks++;
		/*Step 1: run the graphs*/
		{
#if TICKER_MEASUREMENTS
			MSTimeSpec begin, end; /*used to measure time spent in processing one tick*/
			double iload;

			ms_get_cur_time(&begin);
#endif
			run_tasks(s);
			run_graphs(s, s->execution_list, FALSE);
#if TICKER_MEASUREMENTS
			ms_get_cur_time(&end);
			iload = 100 * ((end.tv_sec - begin.tv_sec) * 1000.0 + (end.tv_nsec - begin.tv_nsec) / 1000000.0) /
			        (double)s->interval;
			s->av_load = (smooth_coef * s->av_load) + ((1.0 - smooth_coef) * iload);
#endif
		}
		ms_mutex_unlock(&s->lock);
		/*Step 2: wait for next tick*/
		s->time += s->interval;
		if (!s->params.no_real_time) {
			late = s->wait_next_tick(s->wait_next_tick_data, s->time);
			current_time = ms_get_cur_time_ms();
			if (current_time > late_time_checkpoint + 1000) { // We print max late each 1s
				if (max_late > 0) {                           // We have a counted late
					ms_warning("%s: We are late of %d miliseconds.", s->params.name, max_late);
					max_late = 0; // Reset max
				}
				late_time_checkpoint = current_time; // Reset time
			}
			if (late > s->interval * 5 && late > last_late) {
				max_late = (late > max_late ? late : max_late); // Get the max
				late_tick_time = current_time;
			}
			last_late = late;
		} else {
			if (s->execution_list == NULL) ms_ticker_snooze(s);
		}
		ms_mutex_lock(&s->lock);
		if (late_tick_time) {
			s->late_event.lateMs = late;
			s->late_event.time = late_tick_time;
		}
		s->late_event.current_late_ms = late;
	}
	ms_mutex_unlock(&s->lock);
	if (!s->params.no_real_time) unset_high_prio(precision);
	ms_message("%s thread exiting", s->params.name);

	s->thread_id = 0;
	ms_thread_exit(NULL);
	return NULL;
}

void ms_ticker_set_time_func(MSTicker *ticker, MSTickerTimeFunc func, void *user_data) {
	if (func == NULL) func = get_cur_time_ms;

	ms_mutex_lock(&ticker->cur_time_lock);
	ticker->get_cur_time_ptr = func;
	ticker->get_cur_time_data = user_data;
	/*re-set the origin to take in account that previous function ptr and the
	new one may return different times*/
	ticker->orig = func(user_data) - ticker->time;
	ms_mutex_unlock(&ticker->cur_time_lock);

	ms_message("ms_ticker_set_time_func: ticker's time method updated.");
}

void ms_ticker_set_tick_func(MSTicker *ticker, MSTickerTickFunc func, void *user_data) {
	if (func == NULL) {
		func = wait_next_tick;
		user_data = ticker;
	}
	ticker->wait_next_tick = func;
	ticker->wait_next_tick_data = user_data;
	/*re-set the origin to take in account that previous function ptr and the
	new one may return different times*/
	ticker->orig = ticker->get_cur_time_ptr(user_data) - ticker->time;
	ms_message("ms_ticker_set_tick_func: ticker's tick method updated.");
}

static void print_graph(MSFilter *f, MSTicker *s, bctbx_list_t **unschedulable, bool_t force_schedule) {
	int i;
	MSQueue *l;
	if (f->last_tick != s->ticks) {
		if (filter_can_process(f, s->ticks) || force_schedule) {
			/* this is a candidate */
			f->last_tick = s->ticks;
			ms_message("print_graphs: %s", f->desc->name);
			/* now recurse to next filters */
			for (i = 0; i < f->desc->noutputs; i++) {
				l = f->outputs[i];
				if (l != NULL) {
					print_graph(l->next.filter, s, unschedulable, force_schedule);
				}
			}
		} else {
			/* this filter has not all inputs that have been filled by filters before it. */
			*unschedulable = bctbx_list_prepend(*unschedulable, f);
		}
	}
}

static void print_graphs(MSTicker *s, bctbx_list_t *execution_list, bool_t force_schedule) {
	bctbx_list_t *it;
	bctbx_list_t *unschedulable = NULL;
	for (it = execution_list; it != NULL; it = it->next) {
		print_graph((MSFilter *)it->data, s, &unschedulable, force_schedule);
	}
	/* filters that are part of a loop haven't been called in process() because one of their input refers to a filter
	 * that could not be scheduled (because they could not be scheduled themselves)... Do you understand ?*/
	/* we resolve this by simply assuming that they must be called anyway
	for the loop to run correctly*/
	/* we just recall run_graphs on them, as if they were source filters */
	if (unschedulable != NULL) {
		print_graphs(s, unschedulable, TRUE);
		bctbx_list_free(unschedulable);
	}
}

void ms_ticker_print_graphs(MSTicker *ticker) {
	print_graphs(ticker, ticker->execution_list, FALSE);
}

float ms_ticker_get_average_load(MSTicker *ticker) {
#if !TICKER_MEASUREMENTS
	static bool_t once = FALSE;
	if (once == FALSE) {
		ms_warning("ms_ticker_get_average_load(): ticker load measurements disabled for performance reasons.");
		once = TRUE;
	}
#endif
	return (float)ticker->av_load;
}

uint64_t ms_ticker_get_time(const MSTicker *ticker) {
	return ticker->time;
}

void ms_ticker_get_last_late_tick(MSTicker *ticker, MSTickerLateEvent *ev) {
	bool_t need_lock = ms_thread_self() != ticker->thread_id;
	if (need_lock) ms_mutex_lock(&ticker->lock);
	memcpy(ev, &ticker->late_event, sizeof(MSTickerLateEvent));
	if (need_lock) ms_mutex_unlock(&ticker->lock);
}

static void ms_ticker_synchronizer_reset(MSTickerSynchronizer *ts) {
	memset(ts, 0, sizeof(*ts));
}

void ms_ticker_set_synchronizer(MSTicker *ticker, MSTickerSynchronizer *ts) {
	if (ts) {
		ms_ticker_synchronizer_reset(ts);
		ms_ticker_set_time_func(ticker, (MSTickerTimeFunc)ms_ticker_synchronizer_get_corrected_time, ts);
	} else {
		ms_ticker_set_time_func(ticker, NULL, NULL);
	}
}

void ms_ticker_suspend_tick(MSTicker *ticker) {
	ticker->tick_suspended = TRUE;
}

static uint64_t get_ms(const MSTimeSpec *ts) {
	return (ts->tv_sec * 1000LL) + ((ts->tv_nsec + 500000LL) / 1000000LL);
}

static uint64_t get_wallclock_ms(void) {
	MSTimeSpec ts;
	ms_get_cur_time(&ts);
	return get_ms(&ts);
}

static const double clock_coef = .01;

MSTickerSynchronizer *ms_ticker_synchronizer_new(void) {
	MSTickerSynchronizer *obj = (MSTickerSynchronizer *)ms_new0(MSTickerSynchronizer, 1);
	return obj;
}

void ms_ticker_synchronizer_resync(MSTickerSynchronizer *ts) {
	ts->offset = 0;
	ts->origin_nsamples = 0;
	ts->current_nsamples = 0;
}

double ms_ticker_synchronizer_set_external_time(MSTickerSynchronizer *ts, const MSTimeSpec *time) {
	int64_t sound_time;
	int64_t diff;
	uint64_t wc = get_wallclock_ms();
	uint64_t ms = get_ms(time);
	if (ts->offset == 0) {
		/* In case of resync, the av_skew must be preserved */
		ts->offset = wc - ms - (int64_t)ts->av_skew;
	}
	sound_time = ts->offset + ms;
	diff = wc - sound_time;
	ts->av_skew = (ts->av_skew * (1.0 - clock_coef)) + ((double)diff * clock_coef);

	if (ts->last_log_time == 0) ts->last_log_time = wc;
	else if (wc - ts->last_log_time >= 5000) {
		ts->last_log_time = wc;
#ifndef __ANDROID__
		ms_message("sound/wall clock skew is average=%f ms", ts->av_skew);
#endif
	}
	return ts->av_skew;
}

double ms_ticker_synchronizer_update(MSTickerSynchronizer *ts, uint64_t nb_samples, unsigned int sample_rate) {
	/* It is important that the average clock skew is updated ONLY if the user notifies that nb_samples has changed.
	   Indeed, the fact that the soundcard didn't delivered samples during a period of time doesn't mean that the time
	   has stopped or slowed. What we need is that each time we get new samples, we correlate them with system time to
	   make a correction on the msticker timer. Imagine that the soundcard stops for some reason: without this check the
	   msticker would stop as well.
	*/
	if (ts->sample_rate != sample_rate) {
		ms_ticker_synchronizer_resync(ts);
		ts->sample_rate = sample_rate;
	}
	if (nb_samples == 0) return 0.0; /* ignore a measurement that measured nothing */
	if (ts->origin_nsamples == 0) {  /* setup origin of sample count*/
		ts->current_nsamples = ts->origin_nsamples = nb_samples;
		return 0.0;
	}
	if (nb_samples > ts->current_nsamples) {
		MSTimeSpec timespec;
		uint64_t ms = (1000 * (nb_samples - ts->origin_nsamples)) / (uint64_t)sample_rate;
		ts->current_nsamples = nb_samples;
		timespec.tv_nsec = (ms % 1000) * 1000000LL;
		timespec.tv_sec = ms / 1000LL;
		return ms_ticker_synchronizer_set_external_time(ts, &timespec);
	}
	return ts->av_skew;
}

uint64_t ms_ticker_round(uint64_t ms) {
	return (ms / (uint64_t)TICKER_INTERVAL) * (uint64_t)TICKER_INTERVAL;
}

uint64_t ms_ticker_synchronizer_get_corrected_time(MSTickerSynchronizer *ts) {
	/* round skew to timer resolution in order to avoid adapt the ticker just with statistical "noise" */
	int64_t rounded_skew = (((int64_t)ts->av_skew) / (int64_t)TICKER_INTERVAL) * (int64_t)TICKER_INTERVAL;
	return get_wallclock_ms() - rounded_skew;
}

void ms_ticker_synchronizer_destroy(MSTickerSynchronizer *ts) {
	ms_message("ms_ticker_synchronizer_destroy(): sound/wall clock skew was in average=%f ms", ts->av_skew);
	ms_free(ts);
}
