const MEDIA_FALLBACK = "https://colorado2026.netlify.app/";

const state = {
  trip: null,
  photos: [],
  activeDay: 0,
  map: null,
  routeMap: null,
  markers: [],
  layer: null,
};

function mediaUrl(path, base) {
  if (!path) return "";
  if (/^https?:\/\//i.test(path)) return path;
  return `${base || MEDIA_FALLBACK}${path.replace(/^\//, "")}`;
}

async function loadData() {
  const [trip, photos] = await Promise.all([
    fetch("./data/trip.json").then((r) => r.json()),
    fetch("./data/photos.json").then((r) => r.json()),
  ]);
  state.trip = trip;
  state.photos = photos;
  return trip;
}

function setupHero(trip) {
  const video = document.querySelector(".hero-media");
  const source = video?.querySelector("source");
  if (!source || !video) return;
  source.src = mediaUrl(trip.heroVideo || source.dataset.src, trip.mediaBase);
  video.poster = mediaUrl(trip.heroPoster, trip.mediaBase);
  video.load();
}

function renderTimeline(trip) {
  const root = document.getElementById("timeline");
  root.innerHTML = trip.days
    .map(
      (d, i) => `
      <li style="animation-delay:${0.04 * i}s">
        <div>
          <span class="day-num">Day ${d.day}</span>
          <span class="day-date">${d.date}</span>
        </div>
        <div>
          <h3>${d.title}</h3>
          <p>${d.blurb}</p>
          <p class="day-meta">${d.place} · ${d.count} photos &amp; videos</p>
        </div>
      </li>`
    )
    .join("");
}

function renderChips(trip, targetId, onSelect) {
  const root = document.getElementById(targetId);
  const all = `<button type="button" class="chip is-active" data-day="0">All days</button>`;
  const days = trip.days
    .map((d) => `<button type="button" class="chip" data-day="${d.day}">Day ${d.day}</button>`)
    .join("");
  root.innerHTML = all + days;
  root.addEventListener("click", (e) => {
    const btn = e.target.closest(".chip");
    if (!btn) return;
    root.querySelectorAll(".chip").forEach((c) => c.classList.remove("is-active"));
    btn.classList.add("is-active");
    onSelect(Number(btn.dataset.day));
  });
}

function filteredPhotos(day) {
  return day ? state.photos.filter((p) => p.day === day) : state.photos;
}

function hasValidGps(photo) {
  const lat = Number(photo.lat);
  const lng = Number(photo.lng);
  if (!photo.has_gps || !Number.isFinite(lat) || !Number.isFinite(lng)) return false;
  if (lat === 0 && lng === 0) return false;
  return lat >= -90 && lat <= 90 && lng >= -180 && lng <= 180;
}

// Colorado, plus the Moab stretch of the same mountain loop. Florida stays off this map.
const COLORADO_TRIP = {
  south: 36.9,
  north: 41.1,
  west: -109.9,
  east: -101.9,
};

function inColoradoTrip(photo) {
  if (!hasValidGps(photo)) return false;
  const lat = Number(photo.lat);
  const lng = Number(photo.lng);
  return (
    lat >= COLORADO_TRIP.south &&
    lat <= COLORADO_TRIP.north &&
    lng >= COLORADO_TRIP.west &&
    lng <= COLORADO_TRIP.east
  );
}

function gpsPhotos(day) {
  return filteredPhotos(day)
    .filter(inColoradoTrip)
    .slice()
    .sort((a, b) => a.day - b.day || a.id - b.id);
}

function addTopoLayer(map) {
  // Esri World Topo needs no API key. CARTO raster tiles now watermark "API KEY REQUIRED".
  L.tileLayer(
    "https://server.arcgisonline.com/ArcGIS/rest/services/World_Topo_Map/MapServer/tile/{z}/{y}/{x}",
    {
      attribution:
        "Tiles &copy; Esri &mdash; Esri, USGS, NOAA, and the GIS User Community",
      maxZoom: 18,
    }
  ).addTo(map);
}

function initMap(trip) {
  const el = document.getElementById("leaflet-map");
  state.map = L.map(el, { scrollWheelZoom: false }).setView([39.0, -105.8], 7);
  addTopoLayer(state.map);

  state.layer = L.layerGroup().addTo(state.map);
  plotMarkers(0);
  initRouteMap();

  setTimeout(() => {
    state.map.invalidateSize();
    state.routeMap?.invalidateSize();
  }, 200);
}

function initRouteMap() {
  const el = document.getElementById("route-map");
  if (!el) return;
  state.routeMap = L.map(el, { scrollWheelZoom: false }).setView([39.0, -105.8], 7);
  addTopoLayer(state.routeMap);

  const pts = gpsPhotos(0);
  const bounds = pts.map((p) => [p.lat, p.lng]);
  if (bounds.length > 1) {
    L.polyline(bounds, {
      color: "#c9a227",
      weight: 4,
      opacity: 0.95,
    }).addTo(state.routeMap);
  }
  if (bounds.length) {
    state.routeMap.fitBounds(bounds, { padding: [24, 24], maxZoom: 7 });
  }
}

function plotMarkers(day) {
  if (!state.map || !state.layer) return;
  state.layer.clearLayers();
  const pts = gpsPhotos(day);
  const bounds = pts.map((p) => [p.lat, p.lng]);
  if (bounds.length > 1) {
    L.polyline(bounds, {
      color: "#14281d",
      weight: 2,
      opacity: 0.55,
    }).addTo(state.layer);
  }
  pts.forEach((p) => {
    const marker = L.circleMarker([p.lat, p.lng], {
      radius: 5,
      color: "#14281d",
      weight: 1,
      fillColor: "#c9a227",
      fillOpacity: 0.9,
    });
    marker.bindPopup(
      `<strong>Day ${p.day}</strong><br>${p.caption || ""}<br><span style="opacity:.7">${p.time || ""}</span>`
    );
    marker.on("click", () => openLightbox(p));
    marker.addTo(state.layer);
  });
  const note = document.getElementById("map-note");
  if (bounds.length) {
    if (note) note.hidden = true;
    state.map.fitBounds(bounds, { padding: [28, 28], maxZoom: day ? 10 : 7 });
  } else {
    if (note) {
      note.hidden = false;
      note.textContent = day
        ? "No Colorado GPS photos for this day."
        : "No GPS photos for this day.";
    }
    state.map.setView([39.0, -105.8], 7);
  }
}

function clearMoreButton() {
  document.getElementById("gallery-more")?.remove();
}

function renderGallery(day) {
  const root = document.getElementById("gallery-grid");
  const base = state.trip.mediaBase;
  const items = filteredPhotos(day);
  const limit = day ? items.length : Math.min(items.length, 48);
  const shown = items.slice(0, limit);
  clearMoreButton();

  root.innerHTML = shown
    .map(
      (p) => `
      <button type="button" class="gallery-item" data-id="${p.id}" aria-label="${p.caption || "Open media"}">
        <img src="${mediaUrl(p.thumb, base)}" alt="" loading="lazy" />
        <span class="badge">Day ${p.day}${p.type === "video" ? " · Video" : ""}</span>
      </button>`
    )
    .join("");

  if (!day && items.length > limit) {
    const more = document.createElement("button");
    more.type = "button";
    more.id = "gallery-more";
    more.className = "chip";
    more.style.marginTop = "1rem";
    more.textContent = `Show all ${items.length} items`;
    more.addEventListener("click", () => {
      state.activeDay = 0;
      renderGalleryFull();
      clearMoreButton();
    });
    root.after(more);
  }
}

function renderGalleryFull() {
  const root = document.getElementById("gallery-grid");
  const base = state.trip.mediaBase;
  root.innerHTML = state.photos
    .map(
      (p) => `
      <button type="button" class="gallery-item" data-id="${p.id}" aria-label="${p.caption || "Open media"}">
        <img src="${mediaUrl(p.thumb, base)}" alt="" loading="lazy" />
        <span class="badge">Day ${p.day}${p.type === "video" ? " · Video" : ""}</span>
      </button>`
    )
    .join("");
}

function renderReels(trip) {
  const root = document.getElementById("reels-list");
  root.innerHTML = (trip.videos || [])
    .map(
      (v) => `
      <div class="reel-day">
        <h3>${v.day}</h3>
        <div class="reel-links">
          ${v.clips
            .map((c) => `<a href="${c.url}" target="_blank" rel="noopener noreferrer">${c.label}</a>`)
            .join("")}
        </div>
      </div>`
    )
    .join("");
}

function openLightbox(photo) {
  const box = document.getElementById("lightbox");
  const img = document.getElementById("lightbox-img");
  const video = document.getElementById("lightbox-video");
  const caption = document.getElementById("lightbox-caption");
  const day = document.getElementById("lightbox-day");
  const base = state.trip.mediaBase;
  const url = mediaUrl(photo.url, base);

  if (photo.type === "video") {
    img.hidden = true;
    video.hidden = false;
    video.src = url;
  } else {
    video.hidden = true;
    video.removeAttribute("src");
    img.hidden = false;
    img.src = url;
    img.alt = photo.caption || "";
  }
  caption.textContent = photo.caption || "";
  day.textContent = `Day ${photo.day} · ${photo.time || ""}`;
  box.hidden = false;
  document.body.style.overflow = "hidden";
}

function closeLightbox() {
  const box = document.getElementById("lightbox");
  const video = document.getElementById("lightbox-video");
  box.hidden = true;
  video.pause?.();
  video.removeAttribute("src");
  document.body.style.overflow = "";
}

function wireLightbox() {
  document.getElementById("gallery-grid").addEventListener("click", (e) => {
    const btn = e.target.closest(".gallery-item");
    if (!btn) return;
    const photo = state.photos.find((p) => String(p.id) === btn.dataset.id);
    if (photo) openLightbox(photo);
  });
  document.getElementById("lightbox-close").addEventListener("click", closeLightbox);
  document.getElementById("lightbox").addEventListener("click", (e) => {
    if (e.target.id === "lightbox") closeLightbox();
  });
  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape") closeLightbox();
  });
}

function renderFooter(trip) {
  const el = document.getElementById("footer-stats");
  const s = trip.stats || {};
  el.textContent = `${s.days || 19} days · ${s.media || state.photos.length} media · ${s.gps || 0} GPS pins`;
}

async function main() {
  const trip = await loadData();
  setupHero(trip);
  renderTimeline(trip);
  initMap(trip);
  renderChips(trip, "day-chips", (day) => plotMarkers(day));
  renderChips(trip, "gallery-filters", (day) => {
    state.activeDay = day;
    renderGallery(day);
  });
  renderGallery(0);
  renderReels(trip);
  renderFooter(trip);
  wireLightbox();
}

main().catch((err) => {
  console.error(err);
  document.body.insertAdjacentHTML(
    "afterbegin",
    `<p style="padding:1rem;background:#14281d;color:#f2f6f8">Failed to load trip data. Serve this folder over HTTP (not file://).</p>`
  );
});
