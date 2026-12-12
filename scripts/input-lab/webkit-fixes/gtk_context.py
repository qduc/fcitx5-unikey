"""Connect a GTK3 input method to the public WebKitGTK IM context API."""

from gi.repository import Gdk, Gtk, Pango, WebKit2


class GtkContext(WebKit2.InputMethodContext):
    def __init__(self):
        super().__init__()
        self.gtk = Gtk.IMMulticontext.new()
        self.surrounding = None
        for source, target in (("preedit-start", "preedit-started"),
                               ("preedit-changed", "preedit-changed"),
                               ("preedit-end", "preedit-finished"),
                               ("commit", "committed")):
            self.gtk.connect(source, self.forward, target)
        self.gtk.connect("retrieve-surrounding", self.retrieve_surrounding)
        self.gtk.connect("delete-surrounding", self.delete_surrounding_text)
        self.connect("notify::input-purpose", self.update_input_purpose)
        self.connect("notify::input-hints", self.update_input_hints)

    def forward(self, _gtk, *args):
        *payload, signal = args
        self.emit(signal, *payload)

    def update_input_purpose(self, _context, _property):
        purpose = self.get_input_purpose()
        name = purpose.value_nick.upper().replace("-", "_")
        self.gtk.props.input_purpose = getattr(Gtk.InputPurpose, name, Gtk.InputPurpose.FREE_FORM)
        self.surrounding = None

    def update_input_hints(self, _context, _property):
        hints = self.get_input_hints()
        gtk_hints = Gtk.InputHints.NONE
        for name in ("SPELLCHECK", "LOWERCASE", "UPPERCASE_CHARS", "UPPERCASE_WORDS",
                     "UPPERCASE_SENTENCES", "INHIBIT_OSK"):
            if hints & getattr(WebKit2.InputHints, name):
                gtk_hints |= getattr(Gtk.InputHints, name)
        self.gtk.props.input_hints = gtk_hints

    def retrieve_surrounding(self, gtk):
        # IBus GTK treats a false result as permanent lack of support. WebKit
        # can send the first snapshot after the IM has requested it on focus.
        if self.surrounding is not None:
            text, length, cursor, _ = self.surrounding
            gtk.set_surrounding(text, length, cursor)
        return True

    def delete_surrounding_text(self, _gtk, offset, count):
        if self.surrounding is None or count <= 0:
            return False
        text, _, cursor, anchor = self.surrounding
        if cursor != anchor:
            return False
        try:
            start = len(text.encode("utf-8")[:cursor].decode("utf-8")) + offset
        except UnicodeDecodeError:
            return False
        if not 0 <= start <= len(text) - count:
            return False
        self.emit("delete-surrounding", offset, count)
        return True

    def do_notify_surrounding(self, text, length, cursor_index, selection_index):
        if (self.gtk.props.input_purpose == Gtk.InputPurpose.PASSWORD or
                not 0 <= cursor_index <= length or not 0 <= selection_index <= length or
                len(text.encode("utf-8")) != length):
            self.surrounding = None
            return
        self.surrounding = (text, length, cursor_index, selection_index)
        self.gtk.set_surrounding(text, length, cursor_index)

    def do_set_enable_preedit(self, enabled):
        self.gtk.set_use_preedit(enabled)

    def do_get_preedit(self):
        text, attributes, cursor = self.gtk.get_preedit_string()
        underlines = []
        if attributes is not None:
            iterator = attributes.get_iterator()
            while True:
                if iterator.get(Pango.AttrType.UNDERLINE):
                    start, end = iterator.range()
                    underline = WebKit2.InputMethodUnderline.new(start, end)
                    color = iterator.get(Pango.AttrType.UNDERLINE_COLOR)
                    if color:
                        color = color.as_color().color
                        rgba = Gdk.RGBA()
                        rgba.red = color.red / 65535
                        rgba.green = color.green / 65535
                        rgba.blue = color.blue / 65535
                        rgba.alpha = 1
                        underline.set_color(rgba)
                    underlines.append(underline)
                if not iterator.next():
                    break
        return text, underlines, cursor

    def do_filter_key_event(self, event):
        return self.gtk.filter_keypress(event)

    def do_notify_focus_in(self):
        self.gtk.focus_in()

    def do_notify_focus_out(self):
        self.surrounding = None
        self.gtk.focus_out()

    def do_notify_cursor_area(self, x, y, width, height):
        area = Gdk.Rectangle()
        area.x, area.y, area.width, area.height = x, y, width, height
        self.gtk.set_cursor_location(area)

    def do_reset(self):
        self.gtk.reset()


def install(view):
    context = GtkContext()
    view.set_input_method_context(context)
    view.connect("realize", lambda widget: context.gtk.set_client_window(widget.get_window()))
    view.connect("unrealize", lambda _widget: context.gtk.set_client_window(None))
