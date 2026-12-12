"""Preedit lifecycle for embeds that direct their own editable focus changes."""

from gtk_context import GtkContext


class AppPreeditContext(GtkContext):
    def retrieve_surrounding(self, _gtk):
        return False

    def delete_surrounding_text(self, _gtk, _offset, _count):
        return False

    def do_notify_surrounding(self, _text, _length, _cursor_index, _selection_index):
        pass


def attach_preedit(view):
    """Attach to a realized view after the app's focus action completes."""
    window = view.get_window()
    if window is None:
        raise ValueError("Realize the WebKit view before attaching its input context")
    if isinstance(view.get_input_method_context(), AppPreeditContext):
        raise ValueError("Detach the previous editable's context before attaching a new one")
    context = AppPreeditContext()
    context.gtk.set_client_window(window)
    view.set_input_method_context(context)
    return context


def detach_preedit(view):
    """Request draft cancellation. A live draft ends asynchronously in WebKit."""
    context = view.get_input_method_context()
    if not isinstance(context, AppPreeditContext):
        raise ValueError("The WebKit view has no app-managed preedit context")

    # Clear WebKit's pending composition while the previous field still has focus.
    context.emit("preedit-finished")
    view.set_input_method_context(None)
    # Any callbacks from GTK after detaching cannot reach WebKit.
    context.gtk.focus_out()
    context.gtk.reset()
    context.gtk.set_client_window(None)
