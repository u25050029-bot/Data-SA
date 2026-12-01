"""Read the published national and provincial indicator extracts used by both pack builders."""
import json
from pathlib import Path


EXTRACT = Path(__file__).resolve().parents[1] / "indicators" / "public_indicators.json"
SOURCE_FIELDS = ("source_id", "title", "publisher", "url", "licence", "resale_ok", "cadence")


def read_indicators(path, area_ids):
    """Match country/province names to this tree's codes (e.g. Gauteng is GT or GP)."""
    with open(path, encoding="utf-8") as stream:
        datasets = json.load(stream)
    for dataset in datasets:
        source = tuple(dataset[field] for field in SOURCE_FIELDS) + ("Aggregate statistics",)
        metrics = []
        for name, date, *values in dataset["observations"]:
            if name not in area_ids:  # partial development trees can omit a province
                continue
            if len(values) != len(dataset["metrics"]):
                raise ValueError(f"{dataset['source_id']}: incorrect number of indicators for {name} {date}")
            for key, value in zip(dataset["metrics"], values):
                if value is not None:
                    metrics.append((area_ids[name], key, date, value, None, dataset["source_id"]))
        yield source, metrics
