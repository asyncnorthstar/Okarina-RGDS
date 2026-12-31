"""Version numbers for the public download page."""
import re


def public_version(tag):
    """Return a sortable version or None for malformed tags and internal builds."""
    if not isinstance(tag, str) or not re.fullmatch(r"v[0-9]+\.[0-9]+\.[0-9]+", tag):
        return None
    version = tuple(map(int, tag[1:].split(".")))
    return version if version >= (0, 1, 0) else None
