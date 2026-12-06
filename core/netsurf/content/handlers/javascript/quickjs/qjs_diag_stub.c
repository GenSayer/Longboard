/*
 * qjs_diag_stub.c -- GENERATED from longboard_diag.h: MacSurf's
 * diagnostics subsystem (request/script/task/timer/render tracing),
 * which the QuickJS binding calls into. On NetSurf it records nothing:
 * every function is a no-op and returns 0.
 */

#include "qjs_port.h"

void macsurf_diag_request_record(void *f, int state, int status, int scheme, unsigned long bytes_in, unsigned long bytes_out)
{
}

void macsurf_diag_nav_done(unsigned long nav_id)
{
}

void macsurf_diag_navigation_begin(void)
{
}

long macsurf_diag_serialize_summary(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_prefs(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_gaps(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_network(char *buf, long cap)
{
	return 0;
}

void ms_diag_script_enter(struct ms_diag_scope *s, unsigned long nav_id, int kind, const char *name)
{
}

void ms_diag_script_leave(struct ms_diag_scope *s, int state)
{
}

unsigned long ms_diag_task_enter(struct ms_diag_scope *s, int kind, unsigned long nav_id, unsigned long origin_script, unsigned long extra, const char *name)
{
	return 0;
}

void ms_diag_task_enter_external(struct ms_diag_scope *s, unsigned long task_id, int kind, unsigned long nav_id, unsigned long origin_script, unsigned long extra, const char *name)
{
}

void ms_diag_task_set_script(unsigned long task_id, unsigned long script_id)
{
}

void ms_diag_task_leave(struct ms_diag_scope *s)
{
}

void ms_diag_task_set_jobs(struct ms_diag_scope *s, unsigned long jobs, int capped)
{
}

unsigned long ms_diag_cur_script(void)
{
	return 0;
}

unsigned long ms_diag_cur_task(void)
{
	return 0;
}

unsigned long ms_diag_cur_nav(void)
{
	return 0;
}

long macsurf_diag_serialize_scripts(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_tasks(char *buf, long cap)
{
	return 0;
}

unsigned long ms_diag_operation_begin(int kind, int quality)
{
	return 0;
}

void ms_diag_operation_record(unsigned long op_id, int kind, int phase, int result, int reason, int quality, unsigned long request_id)
{
}

void ms_diag_error_record(unsigned long op_id, unsigned long request_id, int kind, int boundary, int reason, const char *name, const char *message)
{
}

long macsurf_diag_serialize_operations(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_errors(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_pending(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_settlement(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_timers(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_readiness(char *buf, long cap)
{
	return 0;
}

void ms_diag_timer_arm(unsigned long timer_id, unsigned long nav_id, unsigned long script_id, unsigned long task_id, unsigned long ctx_gen)
{
}

void ms_diag_timer_state(unsigned long timer_id, int state)
{
}

void ms_diag_io_timer_expect(unsigned long io_id, const char *target_name)
{
}

void ms_diag_io_timer_native_state(unsigned long io_id, const char *target_name, int state)
{
}

void ms_diag_io_timer_bind(unsigned long io_id, const char *target_name, unsigned long timer_id)
{
}

unsigned long ms_diag_document_open(unsigned long nav, unsigned long frame)
{
	return 0;
}

void ms_diag_document_set_frame(unsigned long doc_id, unsigned long frame)
{
}

void ms_diag_document_set_nav(unsigned long doc_id, unsigned long nav)
{
}

void ms_diag_document_close(unsigned long doc_id)
{
}

unsigned long ms_diag_batch_open(const struct ms_diag_provenance *prov)
{
	return 0;
}

void ms_diag_batch_add(unsigned long batch_id, int mut_kind, unsigned long task)
{
}

void ms_diag_batch_freeze(unsigned long batch_id)
{
}

int ms_diag_batch_provenance(unsigned long batch_id, struct ms_diag_provenance *out)
{
	return 0;
}

unsigned long ms_diag_render_enter(struct ms_diag_render_scope *s, int kind, const struct ms_diag_provenance *prov)
{
	return 0;
}

void ms_diag_render_leave(struct ms_diag_render_scope *s, int result, int reason)
{
}

void ms_diag_render_action(int action)
{
}

unsigned long ms_diag_render_open(struct ms_diag_provenance *prov, int kind)
{
	return 0;
}

void ms_diag_render_slice_push(struct ms_diag_render_scope *s, const struct ms_diag_provenance *prov)
{
}

void ms_diag_render_slice_pop(struct ms_diag_render_scope *s)
{
}

void ms_diag_render_close(unsigned long pass_id, int result, int reason)
{
}

void ms_diag_render_stage(int stage_kind, int result, int reason, int detail, unsigned long bits_old, unsigned long bits_new, const char *tag, int candidate_count)
{
}

void ms_diag_paint_note(void)
{
}

void ms_diag_cur_provenance(struct ms_diag_provenance *out)
{
}

unsigned long ms_diag_cur_doc(void)
{
	return 0;
}

unsigned long ms_diag_cur_frame(void)
{
	return 0;
}

unsigned long ms_diag_cur_batch(void)
{
	return 0;
}

unsigned long ms_diag_cur_pass(void)
{
	return 0;
}

unsigned long ms_diag_cur_paint(void)
{
	return 0;
}

void ms_diag_frame_open(void *bw)
{
}

unsigned long ms_diag_frame_get(const void *bw)
{
	return 0;
}

void ms_diag_frame_close(void *bw)
{
}

long macsurf_diag_serialize_documents(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_mutations(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_layout(char *buf, long cap)
{
	return 0;
}

unsigned long ms_diag_module_id(const char *name)
{
	return 0;
}

void ms_diag_module_record(unsigned long mod_id, unsigned long dep_mod_id, int event_type, int reason, int depth, unsigned long wait_id)
{
}

void ms_diag_module_record_by_name(const char *name, const char *dep_name, int event_type, int reason, int depth, unsigned long wait_id)
{
}

long macsurf_diag_serialize_modules(char *buf, long cap)
{
	return 0;
}

void ms_diag_io_record(unsigned long io_id, int ev_type, const char *target_name, long x, long y, long w, long h, int intersecting, int ratio_pct, int entries)
{
}

long macsurf_diag_serialize_io(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_capabilities(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_css_gaps(char *buf, long cap)
{
	return 0;
}

long macsurf_diag_serialize_gapreport(char *buf, long cap)
{
	return 0;
}
