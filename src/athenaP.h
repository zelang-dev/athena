#ifndef _ATHENA_P_H
#define _ATHENA_P_H

#ifndef _GNU_SOURCE
#	define _GNU_SOURCE
#endif

#ifdef __linux__
#include <X11/XKBlib.h>
#include <X11/keysym.h>
#include <X11/Xutil.h>
#include <X11/X.h>
#include <X11/Xresource.h>
#include <X11/Xos.h>
#include <X11/Intrinsic.h>
#include <X11/Core.h>
#include <X11/Object.h>
#include <X11/Shell.h>
#include <X11/IntrinsicP.h>
#include <X11/CompositeP.h>
#include <X11/StringDefs.h>
#include <X11/Xatom.h>
#include <X11/Xmu/Xmu.h>
#include <X11/Xmu/Converters.h>
#include <X11/xpm.h>
#include <X11/cursorfont.h>

#ifdef NATIVE_XAW
#	include <X11/Xaw/XawInit.h>
#	include <X11/Xaw/Box.h>
#	include <X11/Xaw/Paned.h>
#	include <X11/Xaw/Panner.h>
#	include <X11/Xaw/Dialog.h>
#	include <X11/Xaw/Command.h>
#	include <X11/Xaw/Form.h>
#	include <X11/Xaw/AsciiText.h>

#	include <X11/Xaw/MenuButton.h>
#	include <X11/Xaw/Label.h>
#	include <X11/Xaw/Viewport.h>
#	include <X11/Xaw/Porthole.h>
#	include <X11/Xaw/List.h>
#	include <X11/Xaw/Scrollbar.h>
#	include <X11/Xaw/SimpleMenu.h>
#	include <X11/Xaw/StripChart.h>
#	include <X11/Xaw/SmeBSB.h>
#	include <X11/Xaw/SmeLine.h>
#	include <X11/Xaw/Repeater.h>
#	include <X11/Xaw/Traversal.h>
#	include <X11/Xaw/Tree.h>
#	include <X11/Xaw/Toggle.h>
#	include <X11/Xaw/Cardinals.h>
#else
#	include <Xaw95/XawInit.h>
#	include <Xaw95/Box.h>
#	include <Xaw95/Paned.h>
#	include <Xaw95/Panner.h>
#	include <Xaw95/Dialog.h>
#	include <Xaw95/Command.h>
#	include <Xaw95/Form.h>
#	include <Xaw95/AsciiText.h>

#	include <Xaw95/MenuButton.h>
#	include <Xaw95/Label.h>
#	include <Xaw95/Viewport.h>
#	include <Xaw95/Porthole.h>
#	include <Xaw95/List.h>
#	include <Xaw95/Scrollbar.h>
#	include <Xaw95/StripChart.h>
#	include <Xaw95/SimpleMenu.h>
#	include <Xaw95/SmeBSB.h>
#	include <Xaw95/SmeLine.h>
#	include <Xaw95/Repeater.h>
#	include <Xaw95/Traversal.h>
#	include <Xaw95/Tree.h>
#	include <Xaw95/Toggle.h>
#	include <Xaw95/Cardinals.h>
#endif

#include <stdio.h>
#include <signal.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>
#include <stdbool.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/time.h>
#include <ctype.h>

#include <libgen.h>
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <netdb.h>
#include <arpa/inet.h>
#include <pthread.h>
#endif /* __linux__ */

#include <athena.h>
#include "xrCanvasP.h"
#include "Xaw95/RichtextP.h"

extern void xr_dragdrop_register(Widget shell, Atom *drop_types,
	_platform_cb drop_cb, _platform_cb drag_cb);
extern void xr_drag_source_set(Widget w, const char **mimes, int num_mimes,
	_platform_drag_data_cb data_cb, void *client_data, const xr_drag_preview_t *preview);
extern bool xr_drag_begin(Widget w, const char **mimes, int num_mimes,
	const void *payload, unsigned long payload_len,
	const xr_drag_preview_t *preview, Time event_time);
extern void xr_drag_source_clear(Widget w);
extern void xr_drag_source_update_preview(Widget w, const xr_drag_preview_t *preview);

#endif /* _ATHENA_P_H */