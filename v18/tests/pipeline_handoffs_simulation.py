"""Model the V18 snapshot handoff with skipped jobs and scene replacements.

This exercises the revision protocol independently of Qt and GPU execution.
"""
import random


def simulate(seed):
    rng = random.Random(seed)
    generation = 0
    revision = 0
    state = []
    changed = []
    base = None
    base_revision = 0
    base_generation = -1
    ack_base = None
    ack_revision = 0
    worker_base = None
    worker_revision = 0
    worker_state = []
    pending = None
    submitted = consumed = copied = old_copied = 0

    def consume(job):
        nonlocal ack_base, ack_revision, worker_base, worker_revision
        nonlocal worker_state, consumed
        job_base, rev, delta, expected = job
        if worker_base is not job_base or rev < worker_revision:
            worker_base = job_base
            worker_state = list(job_base[1])
        for index, value in delta:
            worker_state[index] = value
        worker_revision = rev
        ack_base, ack_revision = worker_base, rev
        assert worker_state == expected, (seed, rev, worker_state, expected)
        consumed += 1

    for tick in range(1200):
        if not state or rng.random() < 0.015:
            generation += 1
            revision = 1
            state = [rng.randrange(100) for _ in range(rng.randrange(1, 120))]
            changed = [revision] * len(state)
        elif rng.random() < 0.72:
            revision += 1
            for _ in range(rng.randrange(1, 8)):
                index = rng.randrange(len(state))
                state[index] = rng.randrange(10000)
                changed[index] = revision
        if rng.random() < 0.8:
            if base is None or base_generation != generation:
                # Identity distinguishes a new immutable base from the old one.
                base = (object(), tuple(state))
                base_revision = revision
                base_generation = generation
            start = (ack_revision if ack_base is base
                     and base_revision <= ack_revision <= revision else base_revision)
            delta = [(i, state[i]) for i, r in enumerate(changed) if r > start]
            old_copied += sum(r > base_revision for r in changed)
            copied += len(delta)
            pending = (base, revision, delta, list(state))
            submitted += 1
        if pending and rng.random() < 0.36:
            consume(pending)
            pending = None
    if pending:
        consume(pending)
    return submitted, consumed, copied, old_copied


if __name__ == "__main__":
    totals = [0] * 4
    for seed in range(100):
        for i, value in enumerate(simulate(seed)):
            totals[i] += value
    print("100 scénarios validés · soumissions %d · consommées %d · "
          "éléments capturés %d contre %d avec la base fixe" % tuple(totals))
