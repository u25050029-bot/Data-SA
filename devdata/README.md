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

Country and province cards now compare unemployment with April–June 2026. The national
profile also includes annual life expectancy (2015–2024) and urban population share
(2015–2025). There are no municipal observations for those series in this pack. Median
valuations cover 90 of 213 municipalities. [Stats SA quarter comparison](https://www.statssa.gov.za/publications/P0211/Presentation%20QLFS%20Q3%202026.pdf#page=17),
[life expectancy](https://data.worldbank.org/indicator/SP.DYN.LE00.IN?locations=ZA),
[urban population](https://data.worldbank.org/indicator/SP.URB.TOTL.IN.ZS?locations=ZA).

### City samples

Choose **Explore a city in 3D** on the home panel. Building coverage extends about
3–4 km across each sample. Terrain has a wider footprint, with 115 elevation tiles at
zooms 6–10 plus 115 matching shaded-relief tiles. The building mesh uses heights
estimated from footprint area. The preview includes only single-ring polygons.

| Place | Footprints |
| --- | ---: |
| Noordheuwel | 8,317 |
| Krugersdorp | 6,661 |
| Johannesburg | 3,801 |
| Pretoria | 4,762 |
| Cape Town | 5,426 |
| Roodepoort | 10,506 |

Footprints are from Microsoft's February 2026 South Africa release. To rebuild, download
quadkeys `300300331`, `300301202` and `300231032` from the publisher's index. Run
`python tools/devpack/make_city_samples.py OUTPUT_PACKS CACHE SHARD1.gz SHARD2.gz SHARD3.gz`
with pmtiles, NumPy and Pillow installed. [Microsoft dataset and index](https://github.com/microsoft/GlobalMLBuildingFootprints),
[CDLA Permissive 2.0](licenses/Microsoft-CDLA-Permissive-2.0.txt).

Elevation is decoded from Mapzen Terrarium tiles. The preview averages 4×4 samples per
elevation cell and computes shaded relief from the original tiles. SRTM and GMTED2010
data courtesy of the U.S. Geological Survey. ETOPO1 data courtesy of NOAA and the National
Geophysical Data Center. [Mapzen Terrain Tiles](https://registry.opendata.aws/terrain-tiles/),
[upstream attribution](https://github.com/tilezen/joerd/blob/master/docs/attribution.md).

### Streets, settlements and hexagons

The development directory holds **10 packs**. Alongside the four original files above,
it contains `buildings`, `dem`, `raster-relief`, `base`, `places` and `h3`.

| Pack | Coverage |
| --- | --- |
| `base` | 3,441 distinct OSM road ways and 442 landmarks in six city extracts, plus settlement labels. Zoom 5–14, with streets from zoom 10 and service roads at 14. |
| `places` | 49 named settlements, derived from the development gazetteer and the six sample locations. |
| `h3` | Counts of sampled road ways by midpoint at H3 resolutions 5–9. Each way contributes once at each resolution. Boundary cells have partial coverage. |

The app draws streets and names from `base`. The separate place and hexagon packs are available through the vector tile API.
To rebuild these three files, save one OSM API v0.6 map extract per sample as
`CACHE/<city name>.osm`, using the city centres in `make_city_samples.py` and a bounding box
extending 0.009 degrees east/west and 0.008 degrees north/south. Run
`python tools/devpack/make_base_sample.py devdata/packs CACHE` with the dependencies in the script header.
Street geometry and the derived hexagon counts are available under ODbL.
[© OpenStreetMap contributors](https://www.openstreetmap.org/copyright).

### Production coverage still needed

| Pack family | Input needed for full coverage |
| --- | --- |
| National base, buildings, terrain, places and hexagon metrics | Full basemap and building archives, elevation coverage and the populated PostGIS store |
| Provincial parcels and valuation databases | Cadastre and municipal roll exports for the nine provinces |
| Website vector themes | Published website data folder for grid, water, risk, nature, vote, property, land, places, movement and later releases |
| Raster and year-slider layers | Climate grids, source PNGs, timeline assets and hazard palettes |
| Routing, transit and plot-card supplements | Routing tile bundle, transit patterns and source card exports |

A complete versioned release can be opened with `gsa --data RELEASE`. The release layout and builders are described in [Data rules](../docs/DATA.md).
