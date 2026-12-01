"""Identify the supported European GameCube executable."""
from dataclasses import dataclass
from hashlib import sha256


@dataclass(frozen=True)
class Release:
    game_id: str
    dol_sha256: str
    manual_names: str


EUROPEAN = Release("GXRP08", "6d7bf6d7679d7f36fa9b03aea9116dbe29dfb381550509fd84ff34189953f113",
                   "names-manual.tsv")


def identify(dol, game_id=None):
    digest = sha256(dol).hexdigest()
    if digest == EUROPEAN.dol_sha256 and game_id in (None, EUROPEAN.game_id):
        return EUROPEAN
    raise ValueError(f"Unsupported Command Mission executable (disc {game_id or 'unknown'}, SHA-256 {digest})")
