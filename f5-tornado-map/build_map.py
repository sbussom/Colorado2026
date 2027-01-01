#!/usr/bin/env python3
"""Build F5/EF5 tornado concentration maps for the United States (1950–present).

Data: NOAA Storm Prediction Center tornado database (mag == 5), plus the
official June 20, 2025 Enderlin, ND EF5 (added after the 1950–2024 SPC dump).
"""

from __future__ import annotations

import json
from pathlib import Path

import pandas as pd
import plotly.express as px
import plotly.graph_objects as go
from plotly.subplots import make_subplots

ROOT = Path(__file__).resolve().parent
OUT_DIR = ROOT
ARTIFACTS = Path("/opt/cursor/artifacts/screenshots")

# Notable place names from SPC F5/EF5 list (matched by date + start state)
PLACE_NAMES = {
    ("1953-05-11", "TX"): "Waco",
    ("1953-05-29", "ND"): "Ft. Rice",
    ("1953-06-08", "MI"): "Flint / Beecher",
    ("1953-06-27", "IA"): "Adair",
    ("1953-12-05", "MS"): "Vicksburg",
    ("1955-05-25", "OK"): "Blackwell",
    ("1955-05-25", "KS"): "Udall",
    ("1956-04-03", "MI"): "Grand Rapids / Hudsonville",
    ("1957-05-20", "KS"): "Ruskin Heights (KS–MO)",
    ("1957-06-20", "ND"): "Fargo",
    ("1957-12-18", "IL"): "Sunfield",
    ("1958-06-04", "WI"): "Menomonie / Colfax",
    ("1960-05-05", "OK"): "Prague",
    ("1964-04-03", "TX"): "Wichita Falls",
    ("1964-05-05", "NE"): "Bradshaw",
    ("1965-05-08", "SD"): "Gregory / Colome",
    ("1966-03-03", "MS"): "Jackson",
    ("1966-06-08", "KS"): "Topeka",
    ("1966-10-14", "IA"): "Belmond",
    ("1968-04-23", "OH"): "Gallipolis / Wheelersburg",
    ("1968-05-15", "IA"): "Charles City",  # two IA F5s same day; second handled below
    ("1968-06-13", "MN"): "Tracy",
    ("1970-05-11", "TX"): "Lubbock",
    ("1971-02-21", "LA"): "Delhi / Inverness",
    ("1973-05-06", "TX"): "Valley Mills",
    ("1974-04-03", "IN"): "Daisy Hill",
    ("1974-04-03", "OH"): "Xenia / Sayler Park",  # two OH; refined by lat
    ("1974-04-03", "KY"): "Brandenburg",
    ("1974-04-03", "AL"): "Guin / Tanner / Mt. Hope",
    ("1976-03-26", "OK"): "Spiro",
    ("1976-04-19", "TX"): "Brownwood",
    ("1976-06-13", "IA"): "Jordan",
    ("1977-04-04", "AL"): "Birmingham",
    ("1982-04-02", "OK"): "Broken Bow",
    ("1984-06-07", "WI"): "Barneveld",
    ("1985-05-31", "OH"): "Niles",
    ("1990-03-13", "KS"): "Hesston / Goessel",
    ("1990-08-28", "IL"): "Plainfield",
    ("1991-04-26", "KS"): "Andover",
    ("1992-06-16", "MN"): "Chandler",
    ("1996-07-18", "WI"): "Oakfield",
    ("1997-05-27", "TX"): "Jarrell",
    ("1998-04-08", "AL"): "Oak Grove / Pleasant Grove",
    ("1998-04-16", "TN"): "Waynesboro",
    ("1999-05-03", "OK"): "Bridge Creek / Moore",
    ("2007-05-04", "KS"): "Greensburg",
    ("2008-05-25", "IA"): "Parkersburg",
    ("2011-04-27", "MS"): "Smithville / Preston",
    ("2011-04-27", "AL"): "Hackleburg / Rainsville",
    ("2011-05-22", "MO"): "Joplin",
    ("2011-05-24", "OK"): "El Reno / Piedmont",
    ("2013-05-20", "OK"): "Moore",
    ("2025-06-20", "ND"): "Enderlin",
}


def refine_place(row: pd.Series) -> str:
    key = (row["date"], row["st"])
    # Disambiguate same-day same-state events
    if row["date"] == "1968-05-15" and row["st"] == "IA":
        return "Maynard / Oelwein" if row["slat"] > 42.6 else "Charles City"
    if row["date"] == "1974-04-03" and row["st"] == "OH":
        return "Sayler Park (Cincinnati)" if row["slon"] > -85 else "Xenia"
    if row["date"] == "1974-04-03" and row["st"] == "AL":
        if row["slat"] > 34.3:
            return "Mt. Hope / Tanner area"
        if "Guin" in str(row.get("place", "")):
            return "Guin"
        # Approximate: Guin is west, Tanner north-central
        return "Guin" if row["slon"] < -87.7 else "Tanner / Mt. Hope"
    if row["date"] == "1990-03-13" and row["st"] == "KS":
        return "Goessel" if row["slat"] > 38.2 else "Hesston"
    if row["date"] == "2011-04-27" and row["st"] == "MS":
        return "Preston" if row["slat"] > 33.8 else "Smithville"
    if row["date"] == "2011-04-27" and row["st"] == "AL":
        return "Rainsville / Sylvania" if row["slon"] > -86.2 else "Hackleburg / Phil Campbell"
    return PLACE_NAMES.get(key, row["st"])


def load_events() -> pd.DataFrame:
    df = pd.read_csv(ROOT / "f5_tornadoes_spc.csv")
    enderlin = pd.DataFrame(
        [
            {
                "date": "2025-06-20",
                "time": "23:02:00",
                "st": "ND",
                "slat": 46.5728,
                "slon": -97.6031,
                "elat": 46.687,
                "elon": -97.5803,
                "fat": 3,
                "inj": 0,
                "len": 12.1,
                "wid": 1850,
                "yr": 2025,
            }
        ]
    )
    df = pd.concat([df, enderlin], ignore_index=True)
    df["place"] = df.apply(refine_place, axis=1)
    df["scale"] = df["yr"].apply(lambda y: "EF5" if y >= 2007 else "F5")
    df["label"] = df.apply(
        lambda r: f"{r['place']}, {r['st']} ({r['date']}) — {r['scale']}, {int(r['fat'])} deaths",
        axis=1,
    )
    df["hover"] = df.apply(
        lambda r: (
            f"<b>{r['place']}, {r['st']}</b><br>"
            f"{r['date']} · {r['scale']}<br>"
            f"Fatalities: {int(r['fat'])}<br>"
            f"Path: {r['len']:.1f} mi"
        ),
        axis=1,
    )
    return df


def state_counts(df: pd.DataFrame) -> pd.DataFrame:
    counts = (
        df.groupby("st", as_index=False)
        .size()
        .rename(columns={"size": "count"})
        .sort_values("count", ascending=False)
    )
    return counts


def build_figures(df: pd.DataFrame) -> tuple[go.Figure, go.Figure]:
    counts = state_counts(df)
    count_map = dict(zip(counts["st"], counts["count"]))
    df = df.copy()
    df["state_f5_count"] = df["st"].map(count_map)

    # --- Main concentration map ---
    fig_map = go.Figure()

    # Choropleth: state totals (makes concentration obvious)
    fig_map.add_trace(
        go.Choropleth(
            locations=counts["st"],
            z=counts["count"],
            locationmode="USA-states",
            colorscale=[
                [0.0, "#fff7ec"],
                [0.15, "#fee8c8"],
                [0.35, "#fdd49e"],
                [0.55, "#fdbb84"],
                [0.75, "#fc8d59"],
                [0.9, "#e34a33"],
                [1.0, "#b30000"],
            ],
            colorbar=dict(
                title=dict(text="F5/EF5<br>tornadoes", font=dict(size=12)),
                thickness=14,
                len=0.55,
                x=0.92,
            ),
            marker_line_color="#5c4033",
            marker_line_width=0.6,
            hovertemplate="<b>%{location}</b><br>%{z} F5/EF5 tornadoes<extra></extra>",
            name="State total",
        )
    )

    # Individual touchdown points
    fig_map.add_trace(
        go.Scattergeo(
            lon=df["slon"],
            lat=df["slat"],
            mode="markers",
            marker=dict(
                size=9,
                color="#1a1a1a",
                opacity=0.75,
                line=dict(width=1, color="#ffffff"),
                symbol="circle",
            ),
            text=df["hover"],
            hovertemplate="%{text}<extra></extra>",
            name="Touchdown",
        )
    )

    top = counts.head(3)
    annotation_bits = ", ".join(f"{r.st} ({r.count})" for r in top.itertuples())

    fig_map.update_geos(
        scope="usa",
        projection_type="albers usa",
        showland=True,
        landcolor="#f5f0e6",
        showlakes=True,
        lakecolor="#d6eaf5",
        bgcolor="#faf8f5",
        showcountries=False,
        showsubunits=True,
        subunitcolor="#8a7a6a",
    )
    fig_map.update_layout(
        title=dict(
            text=(
                "<b>Where the strongest tornadoes hit</b><br>"
                "<span style='font-size:14px;color:#555'>"
                f"All {len(df)} official U.S. F5/EF5 tornadoes, 1950–2025 · "
                f"Hottest states: {annotation_bits}"
                "</span>"
            ),
            x=0.02,
            xanchor="left",
            font=dict(size=22, family="Georgia, serif", color="#2c1810"),
        ),
        paper_bgcolor="#faf8f5",
        plot_bgcolor="#faf8f5",
        margin=dict(l=20, r=80, t=90, b=40),
        legend=dict(
            orientation="h",
            yanchor="bottom",
            y=0.02,
            x=0.02,
            bgcolor="rgba(255,255,255,0.7)",
        ),
        height=720,
        width=1100,
        annotations=[
            dict(
                text="Source: NOAA Storm Prediction Center · dots = touchdown points · shading = state count",
                xref="paper",
                yref="paper",
                x=0.0,
                y=-0.02,
                showarrow=False,
                font=dict(size=11, color="#666"),
                xanchor="left",
            )
        ],
    )

    # --- Bar chart ranking ---
    fig_bar = px.bar(
        counts,
        x="st",
        y="count",
        text="count",
        color="count",
        color_continuous_scale=["#fee8c8", "#fdbb84", "#e34a33", "#7f0000"],
        labels={"st": "State", "count": "F5 / EF5 tornadoes"},
    )
    fig_bar.update_traces(textposition="outside", marker_line_width=0)
    fig_bar.update_layout(
        title=dict(
            text="<b>F5/EF5 tornadoes by state</b><br>"
            "<span style='font-size:13px;color:#555'>"
            "Oklahoma, Alabama, and the central Plains dominate</span>",
            x=0.02,
            xanchor="left",
            font=dict(size=20, family="Georgia, serif", color="#2c1810"),
        ),
        paper_bgcolor="#faf8f5",
        plot_bgcolor="#faf8f5",
        coloraxis_showscale=False,
        margin=dict(l=40, r=20, t=80, b=40),
        height=480,
        width=900,
        xaxis=dict(tickfont=dict(size=12), title=""),
        yaxis=dict(title="Count", gridcolor="#e8e0d5", zeroline=False),
    )

    return fig_map, fig_bar


def write_combined_html(fig_map: go.Figure, fig_bar: go.Figure, df: pd.DataFrame) -> Path:
    counts = state_counts(df)
    top = counts.head(5)
    top_sum = int(top["count"].sum())
    insight = (
        f"Of {len(df)} official F5/EF5 tornadoes since 1950, "
        f"<b>{top_sum}</b> ({100 * top_sum / len(df):.0f}%) "
        f"started in five states: "
        + ", ".join(f"<b>{r.st}</b> ({r.count})" for r in top.itertuples())
        + ". The densest cluster is Tornado Alley (OK–KS–TX–IA), with a second "
        "hotspot in Dixie Alley (AL–MS)."
    )

    map_html = fig_map.to_html(full_html=False, include_plotlyjs="cdn")
    bar_html = fig_bar.to_html(full_html=False, include_plotlyjs=False)

    page = f"""<!DOCTYPE html>
<html lang="en">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>U.S. F5 / EF5 Tornadoes — Where They Concentrate</title>
  <style>
    :root {{
      --bg: #faf8f5;
      --ink: #2c1810;
      --muted: #5c4a3a;
      --accent: #b30000;
    }}
    * {{ box-sizing: border-box; }}
    body {{
      margin: 0;
      font-family: "Iowan Old Style", "Palatino Linotype", Palatino, Georgia, serif;
      background: linear-gradient(165deg, #f7f1e6 0%, #faf8f5 40%, #f0e6d8 100%);
      color: var(--ink);
      line-height: 1.45;
    }}
    header {{
      max-width: 1100px;
      margin: 0 auto;
      padding: 2.2rem 1.25rem 0.5rem;
    }}
    header h1 {{
      margin: 0 0 0.35rem;
      font-size: clamp(1.75rem, 3.5vw, 2.4rem);
      letter-spacing: -0.02em;
      font-weight: 700;
    }}
    header p {{
      margin: 0;
      max-width: 42rem;
      color: var(--muted);
      font-size: 1.05rem;
    }}
    .insight {{
      max-width: 1100px;
      margin: 1rem auto 0;
      padding: 0.85rem 1.1rem;
      background: rgba(179, 0, 0, 0.07);
      border-left: 4px solid var(--accent);
      font-size: 1.02rem;
    }}
    .panel {{
      max-width: 1100px;
      margin: 1.25rem auto;
      padding: 0 0.5rem 2rem;
    }}
    footer {{
      max-width: 1100px;
      margin: 0 auto 2rem;
      padding: 0 1.25rem;
      font-size: 0.85rem;
      color: #777;
    }}
  </style>
</head>
<body>
  <header>
    <h1>F5 / EF5 tornadoes across the United States</h1>
    <p>
      Every officially rated F5 (1950–2006) and EF5 (2007–2025) tornado,
      mapped so the concentration of the rarest, most violent storms is obvious.
    </p>
  </header>
  <div class="insight">{insight}</div>
  <div class="panel">{map_html}</div>
  <div class="panel">{bar_html}</div>
  <footer>
    Data: NOAA Storm Prediction Center severe weather database (1950–2024),
    plus NWS Grand Forks EF5 upgrade for Enderlin, ND (June 20, 2025).
    State shading uses touchdown / start state. Ratings are damage-based and rare.
  </footer>
</body>
</html>
"""
    out = OUT_DIR / "index.html"
    out.write_text(page, encoding="utf-8")
    return out


def main() -> None:
    ARTIFACTS.mkdir(parents=True, exist_ok=True)
    df = load_events()
    df.to_csv(ROOT / "f5_ef5_events.csv", index=False)
    counts = state_counts(df)
    counts.to_csv(ROOT / "f5_by_state.csv", index=False)

    fig_map, fig_bar = build_figures(df)
    html_path = write_combined_html(fig_map, fig_bar, df)

    # Static exports for walkthrough / sharing
    map_png = ARTIFACTS / "f5-tornado-us-map.png"
    bar_png = ARTIFACTS / "f5-tornado-by-state.png"
    try:
        fig_map.write_image(str(map_png), scale=2)
        fig_bar.write_image(str(bar_png), scale=2)
        # Also copy next to HTML
        fig_map.write_image(str(OUT_DIR / "f5-tornado-us-map.png"), scale=2)
        fig_bar.write_image(str(OUT_DIR / "f5-tornado-by-state.png"), scale=2)
    except Exception as exc:  # kaleido/chrome may be unavailable
        print(f"PNG export skipped: {exc}")

    summary = {
        "total_events": int(len(df)),
        "by_state": counts.set_index("st")["count"].to_dict(),
        "html": str(html_path),
    }
    (ROOT / "summary.json").write_text(json.dumps(summary, indent=2), encoding="utf-8")
    print(json.dumps(summary, indent=2))
    print(f"Wrote {html_path}")


if __name__ == "__main__":
    main()
