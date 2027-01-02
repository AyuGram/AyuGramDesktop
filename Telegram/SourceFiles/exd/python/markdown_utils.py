from dataclasses import dataclass
from typing import Any, Tuple

from text_formatting import RawEntity, TLEntityType, entity_to_dict, parse_raw

__all__ = ["parse_markdown"]


@dataclass
class ParsedMessage:
    text: str
    entities: Tuple[RawEntity, ...]

    def __iter__(self):
        return iter((self.text, self.entities))

    def __len__(self) -> int:
        return len(self.text)

    def __str__(self) -> str:
        return self.text

    def to_dict(self):
        return {"message": self.text, "entities": [entity_to_dict(e) for e in self.entities]}


MarkdownEntity = RawEntity
ParsedText = ParsedMessage


def _parse(text: Any, parse_mode: str) -> ParsedMessage:
    plain, raw_entities = parse_raw("" if text is None else str(text), parse_mode)
    return ParsedMessage(plain, tuple(raw_entities))


def parse_markdown(markdown: Any) -> ParsedMessage:
    return _parse(markdown, "Markdown")


def parse_html(text: Any) -> ParsedMessage:
    return _parse(text, "HTML")


def count_chars_until(string: str, stop_chars: str, start_index: int = 0) -> int:
    for index, char in enumerate(string[start_index:], start=start_index):
        if char in stop_chars:
            return index - start_index
    return len(string) - start_index


def to_utf16_len(s: str) -> int:
    return len(s.encode("utf-16-le")) // 2


class _EntitiesMap(dict):
    def __missing__(self, key):
        from org.telegram.tgnet import TLRPC
        from text_formatting import _TL_NAMES
        value = getattr(TLRPC, _TL_NAMES[TLEntityType.from_(key).value])
        self[key] = value
        return value


TLRPC_ENTITIES_MAP = _EntitiesMap()
