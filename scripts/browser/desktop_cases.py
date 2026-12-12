"""Desktop editing sequences with their expected committed text."""

from dataclasses import dataclass

BACKSPACE, RIGHT_SHIFT, HOME, LEFT, RIGHT, END = 14, 54, 102, 105, 106, 107


@dataclass(frozen=True)
class Trial:
    name: str
    keys: tuple[str | int, ...]
    expected: str
    seed: str = ""
    selected: bool = False
    fallback: str | None = None
    fast: bool = False
    before_boundary: str | None = None
    carets: tuple[tuple[str, int], ...] = ()


def cases(composer, terminal, *, writer_fcitx=False):
    if composer == "telex":
        acute, retone, raw, shaped, closed, tone = "cas", "casf", "as", "aas", "cans", "f"
        phrase = "xin chaof tieengs vieetj. "
        mixed = "linux xin chaof, editor. "
    else:
        acute, retone, raw, shaped, closed, tone = "ca1", "ca12", "a1", "a61", "can1", "2"
        phrase = "xin chao2 tie6ng1 vie6t5. "
        mixed = "linux xin chao2, editor. "

    yield Trial("commit-boundary", (acute,), "cá ", before_boundary="cá")
    yield Trial("retone-and-shape", (retone, " ", shaped, " "), "cà ấ ")
    yield Trial("fast-passage", (phrase * 5,), "xin chào tiếng việt. " * 5, fast=True)
    yield Trial("mixed-language", (mixed,), "linux xin chào, editor. ")
    yield Trial("backspace-in-word", (closed, BACKSPACE, " "), "cá ")
    yield Trial("backspace-across-word-boundary", ("xin ", acute, " ", BACKSPACE, BACKSPACE, " "), "xin c ")
    yield Trial("restore-raw-keys", (acute, RIGHT_SHIFT, RIGHT_SHIFT, " "), acute + " ")
    yield Trial("restore-after-punctuation", ("xin,", raw, RIGHT_SHIFT, RIGHT_SHIFT, " "), "xin," + raw + " ")
    yield Trial("retone-after-navigation", (acute, LEFT, RIGHT, tone, " "), "cà ",
                fallback="cá" + tone + " ", carets=(("cá", 1), ("cá", 2)))
    if not terminal:
        yield Trial("retone-in-sentence", (HOME, *(RIGHT,) * 6, tone, " "), "giữ mà ; cuối",
                    seed="giữ má; cuối", fallback="giữ má" + tone + " ; cuối",
                    carets=(("giữ má; cuối", 6),))
        yield Trial("replace-selection", (tone, " "), tone + " ", seed="má", selected=True)
    if writer_fcitx:
        yield Trial("retone-after-emoji", (HOME, *(RIGHT,) * 8, tone, " "), "giữ 🙂 mà ; cuối",
                    seed="giữ 🙂 má; cuối", fallback="giữ 🙂 má" + tone + " ; cuối",
                    carets=(("giữ 🙂 má; cuối", 8),))
