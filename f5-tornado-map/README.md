# U.S. F5 / EF5 Tornado Concentration Map

Interactive map and ranking chart of every official **F5** (1950–2006) and **EF5** (2007–2025) tornado in the United States.

## What it shows

- **Choropleth shading** by state so the densest areas stand out immediately
- **Touchdown dots** for each storm
- **Bar chart** ranking states by F5/EF5 count

Open [`index.html`](index.html) in a browser (or regenerate with the script below).

## Data

- NOAA Storm Prediction Center tornado database (`mag == 5`), 1950–2024
- NWS Grand Forks upgrade of the June 20, 2025 **Enderlin, ND** tornado to EF5

## Regenerate

```bash
# Optional: refresh SPC CSV
curl -sL "https://www.spc.noaa.gov/wcm/data/1950-2024_actual_tornadoes.csv" -o /tmp/tornadoes.csv
python3 - <<'PY'
import pandas as pd
df = pd.read_csv("/tmp/tornadoes.csv")
f5 = df[df["mag"] == 5][["date","time","st","slat","slon","elat","elon","fat","inj","len","wid","yr"]]
f5.to_csv("f5_tornadoes_spc.csv", index=False)
PY

python3 build_map.py
```

Requires: `pandas`, `plotly` (optional `kaleido` for PNG export).
