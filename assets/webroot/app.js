(() => {
    const ICONS = {
        play: `<svg class="icon" viewBox="0 0 24 24" fill="currentColor" stroke="none"><polygon points="6 4 20 12 6 20 6 4"></polygon></svg>`,
        pause: `<svg class="icon" viewBox="0 0 24 24" fill="currentColor" stroke="none"><rect x="6" y="4" width="4" height="16" rx="1"></rect><rect x="14" y="4" width="4" height="16" rx="1"></rect></svg>`,
        repeat: `<svg class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><polyline points="17 1 21 5 17 9"></polyline><path d="M3 11V9a4 4 0 0 1 4-4h14"></path><polyline points="7 23 3 19 7 15"></polyline><path d="M21 13v2a4 4 0 0 1-4 4H3"></path></svg>`,
        repeatOne: `<svg class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><polyline points="17 1 21 5 17 9"></polyline><path d="M3 11V9a4 4 0 0 1 4-4h14"></path><polyline points="7 23 3 19 7 15"></polyline><path d="M21 13v2a4 4 0 0 1-4 4H3"></path><path d="M11 10h1v4"></path></svg>`,
        shuffle: `<svg class="icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><polyline points="16 3 21 3 21 8"></polyline><line x1="4" y1="20" x2="21" y2="3"></line><polyline points="21 16 21 21 16 21"></polyline><line x1="15" y1="15" x2="21" y2="21"></line><line x1="4" y1="4" x2="9" y2="9"></line></svg>`,
        volHigh: `<svg class="icon icon-sm" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"></polygon><path d="M15.54 8.46a5 5 0 0 1 0 7.07"></path><path d="M19.07 4.93a10 10 0 0 1 0 14.14"></path></svg>`,
        volLow: `<svg class="icon icon-sm" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"></polygon><path d="M15.54 8.46a5 5 0 0 1 0 7.07"></path></svg>`,
        volMute: `<svg class="icon icon-sm" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><polygon points="11 5 6 9 2 9 2 15 6 15 11 19 11 5"></polygon><line x1="23" y1="9" x2="17" y2="15"></line><line x1="17" y1="9" x2="23" y2="15"></line></svg>`
    };

    const MODE_TITLES = ["Sequential", "Repeat All", "Repeat One", "Shuffle"];

    const state = {
        token: localStorage.getItem("ironlim_remote_token") || "",
        authRequired: false,
        isDraggingProgress: false,
        isDraggingVolume: false,
        progressSyncLockUntil: 0,
        volumeSyncLockUntil: 0,
        lastSeekSentAt: 0,
        lastVolumeSentAt: 0,
        seekThrottleTimer: null,
        volumeThrottleTimer: null,
        lastPosition: 0,
        lastTrackData: null,
        cachedArtwork: [],
        lastVolumeBeforeMute: 0.5,
        currentFilepath: "",
        lyricsData: [],
        lastActiveLyricIdx: -1,
        libraryTracks: [],
        libraryLoaded: false,
        isIOSUnlocked: false,
        showLyrics: localStorage.getItem("ironlim_show_lyrics") !== "0",
        toastTimer: null
    };

    const el = {
        silentAudio: document.getElementById("silent-audio"),
        connDot: document.getElementById("conn-dot"),
        iosBtn: document.getElementById("ios-btn"),
        iosBtnLabel: document.getElementById("ios-btn-label"),
        powerBtn: document.getElementById("power-btn"),
        coverFrame: document.querySelector(".cover-frame"),
        coverImg: document.getElementById("cover"),
        title: document.getElementById("title"),
        artist: document.getElementById("artist"),
        favBtn: document.getElementById("fav-btn"),
        progress: document.getElementById("progress"),
        timeCur: document.getElementById("time-cur"),
        timeTot: document.getElementById("time-tot"),
        modeBtn: document.getElementById("mode-btn"),
        prevBtn: document.getElementById("prev-btn"),
        playBtn: document.getElementById("play-btn"),
        nextBtn: document.getElementById("next-btn"),
        lyricsToggleBtn: document.getElementById("lyrics-toggle-btn"),
        lyricsPanel: document.getElementById("lyrics-panel"),
        lyricsBox: document.getElementById("lyrics-box"),
        muteBtn: document.getElementById("mute-btn"),
        volume: document.getElementById("volume"),
        volVal: document.getElementById("vol-val"),
        libSearch: document.getElementById("lib-search"),
        libRefreshBtn: document.getElementById("lib-refresh-btn"),
        libCount: document.getElementById("lib-count"),
        trackList: document.getElementById("track-list"),
        navPlayer: document.getElementById("nav-player"),
        navLibrary: document.getElementById("nav-library"),
        tabPlayer: document.getElementById("tab-player"),
        tabLibrary: document.getElementById("tab-library"),
        shutdownSheet: document.getElementById("shutdown-sheet"),
        shutdownCancel: document.getElementById("shutdown-cancel"),
        shutdownConfirm: document.getElementById("shutdown-confirm"),
        authSheet: document.getElementById("auth-sheet"),
        authInput: document.getElementById("auth-input"),
        authError: document.getElementById("auth-error"),
        authSubmit: document.getElementById("auth-submit"),
        toast: document.getElementById("toast")
    };

    function formatTime(sec) {
        if (!Number.isFinite(sec) || sec < 0) return "00:00";
        const total = Math.floor(sec);
        const h = Math.floor(total / 3600);
        const m = Math.floor((total % 3600) / 60);
        const s = total % 60;
        if (h > 0) {
            return `${h}:${String(m).padStart(2, "0")}:${String(s).padStart(2, "0")}`;
        }
        return `${String(m).padStart(2, "0")}:${String(s).padStart(2, "0")}`;
    }

    function updateRangeFill(input) {
        const min = parseFloat(input.min) || 0;
        const max = parseFloat(input.max) || 100;
        const val = parseFloat(input.value) || 0;
        const pct = max > min ? Math.max(0, Math.min(100, ((val - min) / (max - min)) * 100)) : 0;
        input.style.setProperty("--pct", pct + "%");
    }

    function showToast(msg) {
        el.toast.textContent = msg;
        el.toast.classList.add("visible");
        clearTimeout(state.toastTimer);
        state.toastTimer = setTimeout(() => el.toast.classList.remove("visible"), 2400);
    }

    function buildArtUrl() {
        const params = new URLSearchParams();
        params.set("t", String(Date.now()));
        if (state.token) params.set("token", state.token);
        return `/api/art?${params.toString()}`;
    }

    async function apiFetch(url, options = {}) {
        const headers = new Headers(options.headers || {});
        if (state.token) {
            headers.set("X-Auth-Token", state.token);
        }
        const res = await fetch(url, { ...options, headers });
        if (res.status === 401) {
            openAuthSheet("Invalid or changed PIN");
            throw new Error("unauthorized");
        }
        return res;
    }

    function openSheet(sheetEl) {
        sheetEl.classList.add("open");
        sheetEl.setAttribute("aria-hidden", "false");
    }

    function closeSheet(sheetEl) {
        sheetEl.classList.remove("open");
        sheetEl.setAttribute("aria-hidden", "true");
    }

    function openAuthSheet(errMsg = "") {
        state.authRequired = true;
        el.authError.textContent = errMsg;
        if (!el.authSheet.classList.contains("open")) {
            el.authInput.value = state.token;
            openSheet(el.authSheet);
        }
    }

    function applyLyricsVisibility() {
        el.lyricsPanel.classList.toggle("hidden", !state.showLyrics);
        el.lyricsToggleBtn.classList.toggle("active-accent", state.showLyrics);
    }

    function switchTab(tabName) {
        const isPlayer = tabName === "player";
        el.tabPlayer.classList.toggle("active", isPlayer);
        el.tabLibrary.classList.toggle("active", !isPlayer);
        el.navPlayer.classList.toggle("active", isPlayer);
        el.navLibrary.classList.toggle("active", !isPlayer);
        if (!isPlayer && !state.libraryLoaded) {
            loadLibrary();
        }
    }

    function sendCommand(cmd) {
        return apiFetch("/api/control/" + cmd, { method: "POST" }).catch(() => {});
    }

    function sendSeekNow(sec) {
        state.lastSeekSentAt = Date.now();
        state.progressSyncLockUntil = Date.now() + 450;
        apiFetch("/api/control/seek?time=" + encodeURIComponent(sec), { method: "POST" }).catch(() => {});
    }

    function seek(sec, immediate = true) {
        if (immediate) {
            clearTimeout(state.seekThrottleTimer);
            state.seekThrottleTimer = null;
            sendSeekNow(sec);
            state.isDraggingProgress = false;
            return;
        }
        const elapsed = Date.now() - state.lastSeekSentAt;
        if (elapsed >= 120) {
            clearTimeout(state.seekThrottleTimer);
            state.seekThrottleTimer = null;
            sendSeekNow(sec);
        } else if (!state.seekThrottleTimer) {
            state.seekThrottleTimer = setTimeout(() => {
                state.seekThrottleTimer = null;
                sendSeekNow(el.progress.value);
            }, 120 - elapsed);
        }
    }

    function sendVolumeNow(val) {
        state.lastVolumeSentAt = Date.now();
        state.volumeSyncLockUntil = Date.now() + 400;
        apiFetch("/api/control/volume?val=" + encodeURIComponent(val), { method: "POST" }).catch(() => {});
    }

    function setVolume(val, immediate = true) {
        if (immediate) {
            clearTimeout(state.volumeThrottleTimer);
            state.volumeThrottleTimer = null;
            sendVolumeNow(val);
            state.isDraggingVolume = false;
            return;
        }
        const elapsed = Date.now() - state.lastVolumeSentAt;
        if (elapsed >= 50) {
            clearTimeout(state.volumeThrottleTimer);
            state.volumeThrottleTimer = null;
            sendVolumeNow(val);
        } else if (!state.volumeThrottleTimer) {
            state.volumeThrottleTimer = setTimeout(() => {
                state.volumeThrottleTimer = null;
                sendVolumeNow(el.volume.value);
            }, 50 - elapsed);
        }
    }

    function scrollLyricIntoCenter(activeEl, instant = false) {
        if (!activeEl || !el.lyricsBox || !state.showLyrics) return;
        const boxRect = el.lyricsBox.getBoundingClientRect();
        if (boxRect.height <= 0) return;
        const lineRect = activeEl.getBoundingClientRect();
        const targetTop = el.lyricsBox.scrollTop + (lineRect.top - boxRect.top) - (el.lyricsBox.clientHeight * 0.5) + (activeEl.offsetHeight * 0.5);
        el.lyricsBox.scrollTo({ top: Math.max(0, targetTop), behavior: instant ? "auto" : "smooth" });
    }

    function syncActiveLyric(position, forceScroll = false, instant = false) {
        if (!state.showLyrics || state.lyricsData.length === 0) return;
        let activeIdx = -1;
        for (let i = 0; i < state.lyricsData.length; i++) {
            if (position >= state.lyricsData[i].time) activeIdx = i;
            else break;
        }
        if (activeIdx !== -1 && (activeIdx !== state.lastActiveLyricIdx || forceScroll)) {
            const prevEl = el.lyricsBox.querySelector(".lyric-line.active");
            if (prevEl) prevEl.classList.remove("active");
            const activeEl = document.getElementById(`lyric-${activeIdx}`);
            if (activeEl) {
                activeEl.classList.add("active");
                scrollLyricIntoCenter(activeEl, instant);
            }
            state.lastActiveLyricIdx = activeIdx;
        }
    }

    function playTrack(filepath) {
        apiFetch("/api/control/playtrack?path=" + encodeURIComponent(filepath), { method: "POST" })
            .then(() => switchTab("player"))
            .catch(() => {});
    }

    async function requestShutdown() {
        closeSheet(el.shutdownSheet);
        try {
            const res = await apiFetch("/api/control/shutdown", { method: "POST" });
            if (res.status === 403) {
                showToast("Remote shutdown is disabled on PC");
                return;
            }
            if (res.ok) {
                showToast("Shutdown command sent");
            }
        } catch {
            showToast("Failed to reach PC");
        }
    }

    function updateVolumeIcon(vol) {
        if (vol <= 0.001) el.muteBtn.innerHTML = ICONS.volMute;
        else if (vol < 0.5) el.muteBtn.innerHTML = ICONS.volLow;
        else el.muteBtn.innerHTML = ICONS.volHigh;
    }

    function updateModeButton(mode) {
        if (mode === 2) el.modeBtn.innerHTML = ICONS.repeatOne;
        else if (mode === 3) el.modeBtn.innerHTML = ICONS.shuffle;
        else el.modeBtn.innerHTML = ICONS.repeat;

        el.modeBtn.classList.toggle("active-accent", mode !== 0);
        el.modeBtn.title = MODE_TITLES[mode] || MODE_TITLES[0];
    }

    function renderTrackList(filterText = "") {
        const kw = filterText.trim().toLowerCase();
        const filtered = kw
            ? state.libraryTracks.filter(t =>
                (t.title || "").toLowerCase().includes(kw) ||
                (t.artist || "").toLowerCase().includes(kw) ||
                (t.album || "").toLowerCase().includes(kw))
            : state.libraryTracks;

        el.libCount.textContent = `${filtered.length} / ${state.libraryTracks.length}`;
        el.trackList.textContent = "";

        if (filtered.length === 0) {
            const empty = document.createElement("div");
            empty.className = "list-placeholder";
            empty.textContent = kw ? "No matching tracks" : "Library is empty";
            el.trackList.appendChild(empty);
            return;
        }

        const frag = document.createDocumentFragment();
        filtered.forEach(track => {
            const row = document.createElement("div");
            row.className = "track-item";
            if (track.filepath === state.currentFilepath) {
                row.classList.add("playing");
            }
            row.addEventListener("click", () => playTrack(track.filepath));

            const info = document.createElement("div");
            info.className = "track-item-info";

            const titleEl = document.createElement("p");
            titleEl.className = "track-item-title";
            titleEl.textContent = track.title || "Unknown";

            const subEl = document.createElement("p");
            subEl.className = "track-item-sub";
            subEl.textContent = `${track.artist || "Unknown"} · ${track.album || ""}`;

            info.appendChild(titleEl);
            info.appendChild(subEl);

            const durEl = document.createElement("span");
            durEl.className = "mono-num track-item-dur";
            durEl.textContent = formatTime(track.duration);

            row.appendChild(info);
            row.appendChild(durEl);
            frag.appendChild(row);
        });

        el.trackList.appendChild(frag);
    }

    async function loadLibrary() {
        try {
            const res = await apiFetch("/api/library/tracks");
            if (!res.ok) throw new Error("load failed");
            state.libraryTracks = await res.json();
            state.libraryLoaded = true;
            renderTrackList(el.libSearch.value);
        } catch (err) {
            if (err.message !== "unauthorized") {
                el.trackList.textContent = "";
                const msg = document.createElement("div");
                msg.className = "list-placeholder";
                msg.textContent = "Failed to load library. Check PC connection";
                el.trackList.appendChild(msg);
            }
        }
    }

    async function loadLyrics() {
        try {
            const res = await apiFetch("/api/lyrics");
            if (!res.ok) return;
            state.lyricsData = await res.json();
            state.lastActiveLyricIdx = -1;
            el.lyricsBox.textContent = "";

            if (!state.lyricsData.length) {
                const empty = document.createElement("div");
                empty.className = "lyrics-empty";
                empty.textContent = "No synchronized lyrics";
                el.lyricsBox.appendChild(empty);
                return;
            }

            const padTop = document.createElement("div");
            padTop.style.height = "52px";
            el.lyricsBox.appendChild(padTop);

            state.lyricsData.forEach((line, idx) => {
                const div = document.createElement("div");
                div.className = "lyric-line";
                div.id = `lyric-${idx}`;
                div.textContent = line.text;
                div.addEventListener("click", () => seek(line.time));
                el.lyricsBox.appendChild(div);
            });

            const padBot = document.createElement("div");
            padBot.style.height = "52px";
            el.lyricsBox.appendChild(padBot);
            requestAnimationFrame(() => syncActiveLyric(state.lastPosition, true, true));
        } catch {}
    }

    /* iOS Lock Screen & Control Center */
    function setupMediaSessionHandlers() {
        if (!("mediaSession" in navigator)) return;
        navigator.mediaSession.setActionHandler("play", () => {
            sendCommand("playpause");
            el.silentAudio.play().catch(() => {});
        });
        navigator.mediaSession.setActionHandler("pause", () => {
            sendCommand("playpause");
            el.silentAudio.pause();
        });
        navigator.mediaSession.setActionHandler("previoustrack", () => {
            sendCommand("prev");
            if (el.silentAudio.paused) el.silentAudio.play().catch(() => {});
        });
        navigator.mediaSession.setActionHandler("nexttrack", () => {
            sendCommand("next");
            if (el.silentAudio.paused) el.silentAudio.play().catch(() => {});
        });
        try {
            navigator.mediaSession.setActionHandler("seekto", (d) => {
                if (d.seekTime !== undefined) seek(d.seekTime);
            });
        } catch {}
    }

    function buildArtworkDataUrls(imgEl) {
        const sizes = [96, 256, 512];
        const results = [];
        for (const sz of sizes) {
            try {
                const canvas = document.createElement("canvas");
                canvas.width = sz;
                canvas.height = sz;
                const ctx = canvas.getContext("2d");
                if (imgEl && imgEl.complete && imgEl.naturalWidth > 0) {
                    const iw = imgEl.naturalWidth;
                    const ih = imgEl.naturalHeight;
                    const side = Math.min(iw, ih);
                    const sx = (iw - side) * 0.5;
                    const sy = (ih - side) * 0.5;
                    ctx.drawImage(imgEl, sx, sy, side, side, 0, 0, sz, sz);
                } else {
                    ctx.fillStyle = "#19191b";
                    ctx.fillRect(0, 0, sz, sz);
                    ctx.strokeStyle = "#3baedb";
                    ctx.lineWidth = Math.max(2, sz * 0.03);
                    ctx.beginPath();
                    ctx.arc(sz * 0.5, sz * 0.5, sz * 0.32, 0, Math.PI * 2);
                    ctx.stroke();
                    ctx.fillStyle = "#3baedb";
                    ctx.beginPath();
                    ctx.arc(sz * 0.5, sz * 0.5, sz * 0.08, 0, Math.PI * 2);
                    ctx.fill();
                }
                results.push({
                    src: canvas.toDataURL("image/jpeg", 0.9),
                    sizes: `${sz}x${sz}`,
                    type: "image/jpeg"
                });
            } catch {}
        }
        return results;
    }

    function applyMediaSessionMetadata() {
        if (!state.isIOSUnlocked || !("mediaSession" in navigator) || !state.lastTrackData) return;
        const data = state.lastTrackData;
        const artwork = state.cachedArtwork.length > 0
            ? state.cachedArtwork
            : buildArtworkDataUrls(null);

        try {
            navigator.mediaSession.metadata = new MediaMetadata({
                title: data.title || "Ironlim Remote",
                artist: data.artist || "Ironlim Player",
                album: data.album || "",
                artwork
            });
        } catch {}
    }

    function unlockIOSControlCenter() {
        if ("audioSession" in navigator) {
            try { navigator.audioSession.type = "playback"; } catch {}
        }
        el.silentAudio.play().then(() => {
            state.isIOSUnlocked = true;
            el.iosBtn.classList.add("activated");
            el.iosBtnLabel.textContent = "Lock Active";
            if ("mediaSession" in navigator) {
                setupMediaSessionHandlers();
                navigator.mediaSession.playbackState = (state.lastTrackData && !state.lastTrackData.isPlaying) ? "paused" : "playing";
                applyMediaSessionMetadata();
                if (state.lastTrackData) updateMediaSessionTimeline(state.lastTrackData);
            }
            showToast("iOS Lock Screen controls active");
        }).catch(() => {
            showToast("Activation failed. Try again");
        });
    }

    function updateMediaSessionTimeline(data) {
        if (!state.isIOSUnlocked || !("mediaSession" in navigator) || !("setPositionState" in navigator.mediaSession)) return;
        if (data.duration > 0 && Number.isFinite(data.duration)) {
            try {
                navigator.mediaSession.setPositionState({
                    duration: data.duration,
                    playbackRate: data.speed || 1.0,
                    position: Math.min(Math.max(0, data.position), data.duration)
                });
            } catch {}
        }
    }

    async function pollState() {
        if (state.authRequired) return;
        try {
            const res = await apiFetch("/api/state");
            if (!res.ok) throw new Error("state error");
            const data = await res.json();

            el.connDot.classList.add("online");
            el.connDot.classList.remove("offline");

            state.lastTrackData = data;
            el.title.textContent = data.title || "No Track Selected";
            el.artist.textContent = data.album ? `${data.artist || "Unknown"} · ${data.album}` : (data.artist || "");
            el.playBtn.innerHTML = data.isPlaying ? ICONS.pause : ICONS.play;
            document.title = data.title ? `${data.title} - Ironlim` : "Ironlim Remote";

            if (state.isIOSUnlocked) {
                if (data.isPlaying && el.silentAudio.paused) el.silentAudio.play().catch(() => {});
                else if (!data.isPlaying && !el.silentAudio.paused) el.silentAudio.pause();
                if ("mediaSession" in navigator) {
                    navigator.mediaSession.playbackState = data.isPlaying ? "playing" : "paused";
                }
            }

            updateModeButton(data.playMode);
            el.favBtn.classList.toggle("active-heart", Boolean(data.isFavorite));

            if (data.filepath !== state.currentFilepath) {
                state.currentFilepath = data.filepath || "";
                state.cachedArtwork = [];
                if (state.currentFilepath) {
                    el.coverFrame.classList.remove("no-art");
                    el.coverImg.src = buildArtUrl();
                } else {
                    el.coverFrame.classList.add("no-art");
                    state.cachedArtwork = buildArtworkDataUrls(null);
                }
                loadLyrics();
                if (state.libraryLoaded) renderTrackList(el.libSearch.value);
                applyMediaSessionMetadata();
            }

            updateMediaSessionTimeline(data);
            state.lastPosition = data.position || 0;

            const now = Date.now();
            if (!state.isDraggingProgress && now >= state.progressSyncLockUntil) {
                const dur = data.duration > 0 ? data.duration : 0;
                el.progress.max = dur > 0 ? dur : 100;
                el.progress.value = dur > 0 ? Math.min(data.position, dur) : 0;
                updateRangeFill(el.progress);
                el.timeCur.textContent = formatTime(data.position);
                el.timeTot.textContent = dur > 0 ? formatTime(dur) : "LIVE";
            }

            if (!state.isDraggingVolume && now >= state.volumeSyncLockUntil && typeof data.volume === "number") {
                const maxVol = data.volume > 1.0 ? 2.0 : 1.0;
                el.volume.max = String(maxVol);
                el.volume.value = String(data.volume);
                updateRangeFill(el.volume);
                const pct = Math.round(data.volume * 100);
                el.volVal.textContent = `${pct}%`;
                el.volVal.classList.toggle("overdrive", pct > 100);
                updateVolumeIcon(data.volume);
                if (data.volume > 0.01) state.lastVolumeBeforeMute = data.volume;
            }

            if (!state.isDraggingProgress) {
                syncActiveLyric(data.position);
            }
        } catch (err) {
            if (err.message !== "unauthorized") {
                el.connDot.classList.remove("online");
                el.connDot.classList.add("offline");
            }
        }
    }

    /* Event Bindings */
    el.coverImg.addEventListener("error", () => {
        el.coverFrame.classList.add("no-art");
        state.cachedArtwork = buildArtworkDataUrls(null);
        applyMediaSessionMetadata();
    });
    el.coverImg.addEventListener("load", () => {
        el.coverFrame.classList.remove("no-art");
        state.cachedArtwork = buildArtworkDataUrls(el.coverImg);
        applyMediaSessionMetadata();
    });
    document.addEventListener("visibilitychange", () => {
        if (state.isIOSUnlocked && !document.hidden) {
            applyMediaSessionMetadata();
        }
    });

    el.iosBtn.addEventListener("click", unlockIOSControlCenter);
    el.powerBtn.addEventListener("click", () => openSheet(el.shutdownSheet));
    el.shutdownCancel.addEventListener("click", () => closeSheet(el.shutdownSheet));
    el.shutdownConfirm.addEventListener("click", requestShutdown);
    el.shutdownSheet.addEventListener("click", (e) => {
        if (e.target === el.shutdownSheet) closeSheet(el.shutdownSheet);
    });

    el.authSubmit.addEventListener("click", async () => {
        const candidate = el.authInput.value.trim();
        state.token = candidate;
        localStorage.setItem("ironlim_remote_token", candidate);
        state.authRequired = false;
        el.authError.textContent = "";
        try {
            const res = await apiFetch("/api/state");
            if (res.ok) {
                closeSheet(el.authSheet);
                pollState();
                if (state.libraryLoaded) loadLibrary();
            }
        } catch {}
    });

    el.favBtn.addEventListener("click", () => sendCommand("favorite"));
    el.modeBtn.addEventListener("click", () => sendCommand("mode"));
    el.prevBtn.addEventListener("click", () => sendCommand("prev"));
    el.playBtn.addEventListener("click", () => sendCommand("playpause"));
    el.nextBtn.addEventListener("click", () => sendCommand("next"));

    el.lyricsToggleBtn.addEventListener("click", () => {
        state.showLyrics = !state.showLyrics;
        localStorage.setItem("ironlim_show_lyrics", state.showLyrics ? "1" : "0");
        applyLyricsVisibility();
        if (state.showLyrics) {
            requestAnimationFrame(() => syncActiveLyric(state.lastPosition, true, true));
        }
    });

    el.progress.addEventListener("input", () => {
        state.isDraggingProgress = true;
        const pos = parseFloat(el.progress.value);
        el.timeCur.textContent = formatTime(pos);
        updateRangeFill(el.progress);
        syncActiveLyric(pos);
        seek(pos, false);
    });
    el.progress.addEventListener("change", () => seek(el.progress.value, true));

    el.volume.addEventListener("input", () => {
        state.isDraggingVolume = true;
        const v = parseFloat(el.volume.value);
        const pct = Math.round(v * 100);
        el.volVal.textContent = `${pct}%`;
        el.volVal.classList.toggle("overdrive", pct > 100);
        updateRangeFill(el.volume);
        updateVolumeIcon(v);
        setVolume(v, false);
    });
    el.volume.addEventListener("change", () => setVolume(el.volume.value, true));

    el.muteBtn.addEventListener("click", () => {
        const cur = parseFloat(el.volume.value);
        if (cur > 0.001) {
            state.lastVolumeBeforeMute = cur;
            setVolume(0);
        } else {
            setVolume(state.lastVolumeBeforeMute || 0.5);
        }
    });

    el.libSearch.addEventListener("input", () => renderTrackList(el.libSearch.value));
    el.libRefreshBtn.addEventListener("click", () => {
        loadLibrary();
        showToast("Library refreshed");
    });

    el.navPlayer.addEventListener("click", () => switchTab("player"));
    el.navLibrary.addEventListener("click", () => switchTab("library"));

    /* Init */
    el.playBtn.innerHTML = ICONS.play;
    updateModeButton(1);
    applyLyricsVisibility();
    el.coverFrame.classList.add("no-art");
    updateRangeFill(el.progress);
    updateRangeFill(el.volume);

    pollState();
    setInterval(pollState, 350);
})();