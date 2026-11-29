# LT2.006 — preflight A/B
{
  "scope": "Independent executable JavaScript models; no native build or GPU test",
  "abi": {
    "params": 11376,
    "indexMax": 524288
  },
  "budgets": 100000,
  "globalAccepted": 56057,
  "topology": {
    "triangles": 2048,
    "local": {
      "unique": 5346,
      "joined": 399
    },
    "global": {
      "unique": 1089,
      "joined": 3008
    },
    "nonManifold": {
      "unique": 9,
      "joined": 0
    }
  },
  "index": {
    "regions": 1024,
    "samples": 102400,
    "tests": 13414400,
    "falseNegatives": 0,
    "visits": 1627,
    "meanLights": 1.5888671875
  },
  "cache": {
    "submitted": 19012,
    "duplicates": 0,
    "epochs": 3
  },
  "continuity": {
    "edgeCases": 100000,
    "maxGap": 0
  }
}
 
## Scope
Tests executed in independent JS models, plus static review of native source, not a native compile. Group-light index cap is 256, not unlimited; the priority hint scans at most 256 scene lights (not a guarantee of a lower CPU scene-build cost). Additional interior sampling, per-light visibility cache and continuous reconstruction remain unimplemented. For future validation, measure preparation overhead, index update cost, frame timings, local-light count, candidate/sample counts, converged screenshots and shadow leakage. Current PHOTO-006 tests still require explicit build authorization.