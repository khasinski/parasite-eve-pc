#ifndef PE_RE_ROUTE_TRACE_H
#define PE_RE_ROUTE_TRACE_H
/* Record the script state around every frame of the route into `path` (tools/re2_trace/re2_trace.h), for
 * tools/re2_trace_diff.py. Nothing with no path. 0 on success. */
int pe_re_route_trace_begin(const char *path);
/* 0 when all of it was written. */
int pe_re_route_trace_end(void);
#endif
