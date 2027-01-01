"""Source-tracked private evidence for the poetry reading. No language model dependencies."""

from dataclasses import asdict, dataclass
import math

from meeting import PEOPLE


FACTS = {
    "guests": "60 guests are coming",
    "garden_seats": "The Garden seats 80",
    "atrium_seats": "The Atrium seats 70",
    "garden_quiet": "The Garden will be quiet during the reading",
    "atrium_quiet": "The Atrium will be quiet during the reading",
}
THRESHOLD = 0.75


@dataclass(frozen=True)
class Source:
    label: str
    fact: str
    supports: bool
    reliability: float

    def __post_init__(self):
        if (self.fact not in FACTS or not self.label.strip() or type(self.supports) is not bool
                or not 0.5 <= self.reliability < 1):
            raise ValueError("invalid source")

    def claim(self):
        if not self.supports and self.fact == "garden_quiet":
            return "Drilling will make the Garden noisy during the reading"
        return FACTS[self.fact] if self.supports else "Disputes the claim: " + FACTS[self.fact]


# These are invented reliability assumptions for one simulation. Each ID identifies
# one origin, including when a different participant passes along the same document.
SOURCES = {
    "estimate": Source("RSVP estimate", "guests", True, 0.82),
    "garden_plan": Source("Garden floor plan", "garden_seats", True, 0.84),
    "atrium_plan": Source("Atrium floor plan", "atrium_seats", True, 0.88),
    "walk": Source("Yesterday's walkthrough", "garden_quiet", True, 0.80),
    "tickets": Source("Ticket count", "guests", True, 0.99),
    "chairs": Source("Chair inspection", "garden_seats", True, 0.98),
    "soundcheck": Source("Atrium sound check", "atrium_quiet", True, 0.95),
    "notice": Source("Drilling notice", "garden_quiet", False, 0.98),
}
COMMON = ("estimate", "garden_plan", "atrium_plan", "walk")
PRIVATE = {"Mara": "tickets", "Ivo": "chairs", "Bea": "soundcheck", "Nico": "notice"}


def catalogue():
    return {key: dict(**asdict(src), claim=src.claim()) for key, src in SOURCES.items()}


def initial_records():
    return {name: (*COMMON, PRIVATE[name]) for name in PEOPLE}


def probability(fact, records, sources=SOURCES):
    """Neutral prior, conditionally independent reports and symmetric error rates."""
    if fact not in FACTS:
        raise ValueError("unknown fact")
    terms = []
    for key in dict.fromkeys(records):
        src = sources[key]
        if src.fact == fact:
            p = src.reliability
            weight = math.log(p) - math.log1p(-p)
            terms.append(weight if src.supports else -weight)
    odds = math.fsum(terms)
    tail = math.exp(-abs(odds))
    return (1 if odds >= 0 else tail) / (1 + tail)


def recommend(probabilities):
    # The known attendance and both listed capacities meet the scenario's size
    # requirement. Uncertainty in any required proposition can still block a venue.
    for venue in ("Garden", "Atrium"):
        requirements = ("guests", venue.lower() + "_seats", venue.lower() + "_quiet")
        if all(probabilities[key] >= THRESHOLD for key in requirements):
            return venue
    return "Wait"


def snapshot(records, sources=SOURCES):
    """Compute fresh immutable-by-value observations for the log and each intervention."""
    states = {}
    for name, keys in records.items():
        probabilities = {fact: probability(fact, keys, sources) for fact in FACTS}
        states[name] = dict(probabilities=probabilities, sources=list(dict.fromkeys(keys)),
                            recommendation=recommend(probabilities))
    return states


def share(records, speaker, cards, listeners):
    """Apply explicit attachments only. Words, echoes and ballots cannot forge a source."""
    if not set(cards) <= set(records[speaker]):
        raise ValueError("cannot share a missing source")
    updated = records.copy()
    changes = []
    for key in cards:
        fact = SOURCES[key].fact
        for name in records:
            if name == speaker:
                continue
            before = probability(fact, updated[name])
            if name not in listeners:
                status = "missed"
            elif key in updated[name]:
                status = "duplicate"
            else:
                status = "added"
                updated[name] = (*updated[name], key)
            changes.append(dict(agent=name, source=key, status=status, before=before,
                                after=probability(fact, updated[name])))
    return updated, changes


def without(records, excluded):
    """Remove an original and all relays from every private file."""
    return {name: tuple(k for k in keys if k != excluded) for name, keys in records.items()}
