# Development data pack

Small packs the back-end, app, tests and CI run on, so nothing needs the 30 GB data store.

Built with:

```
python tools/devpack/make_devpack.py <project files>/grid-of-sa/design/ui-research-2026/prototype/data.json
```

| File | Size | Holds |
|---|---|---|
| `packs/admin.pmtiles` | 1.3 MB | province, municipality, label layers, z0-10 |
| `packs/grid.pmtiles` | 1.6 MB | line (kV, inferred), facility (substations, power stations), z0-10 |
| `packs/find.json` | 0.3 MB | the website's Find data (`data/x/find.json`): municipality outlines and figures, NTCSA free capacity, dams, airports, ports, power stations, towns |
| `packs/pack.sqlite` | 0.3 MB | place tree (country, 9 provinces, 213 municipalities), metrics, sources, FTS5 search |

Sources: Stats SA Census 2022, municipal valuation rolls (medians only), IEC LGE 2026, OpenStreetMap
(ODbL), NTCSA GCCA 2025, MDB boundaries (simplified). No owner names or ID numbers.

Open the South Africa or a province area card for official unemployment, employment-to-population
and labour force participation rates for July–September 2026. The South Africa card also lists
annual real GDP growth from 2020 to 2025. Type `SOURCES` to look up publishers and reuse terms.

The development and production builders read the same [offline observations](../datastore/indicators/public_indicators.json).
The labour figures come from the provincial summary on [page 9 of the Stats SA QLFS](https://www.statssa.gov.za/publications/P0211/P02113rdQuarter2026.pdf#page=14).
The GDP figures are percentages from [World Development Indicators](https://data.worldbank.org/indicator/NY.GDP.MKTP.KD.ZG?locations=ZA).
