(function () {
  "use strict";

  var ROOT_PREFIX = document.documentElement.getAttribute("data-root") || "./";

  /* 1. Theme Persistence (light-first editorial default) */
  var savedTheme = null;
  try { savedTheme = localStorage.getItem("fastci-theme-v2"); } catch (e) {}
  var initialTheme = savedTheme || "light";
  document.documentElement.setAttribute("data-theme", initialTheme);

  function updateThemeButton(btn) {
    if (!btn) return;
    var isDark = document.documentElement.getAttribute("data-theme") === "dark";
    btn.setAttribute("aria-label", isDark ? "Switch to light mode" : "Switch to dark mode");
    btn.title = isDark ? "Switch to light mode" : "Switch to dark mode";
    btn.innerHTML = isDark
      ? '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="5"/><line x1="12" y1="1" x2="12" y2="3"/><line x1="12" y1="21" x2="12" y2="23"/><line x1="4.22" y1="4.22" x2="5.64" y2="5.64"/><line x1="18.36" y1="18.36" x2="19.78" y2="19.78"/><line x1="1" y1="12" x2="3" y2="12"/><line x1="21" y1="12" x2="23" y2="12"/><line x1="4.22" y1="19.78" x2="5.64" y2="18.36"/><line x1="18.36" y1="5.64" x2="19.78" y2="4.22"/></svg>'
      : '<svg width="15" height="15" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M21 12.79A9 9 0 1 1 11.21 3 7 7 0 0 0 21 12.79z"/></svg>';
  }

  /* 2. Search Index */
  var SEARCH_INDEX = [
    { title: "FastCi — Overview & Benchmarks", path: "index.html", section: "Home", tags: "fastci landing overview quickstart benchmarks security fil-c ai toolkit cli license" },
    { title: "Download FastCi Desktop", path: "download.html", section: "Desktop", tags: "download desktop app dashboard gpui windows macos linux workers fleet saved time actions" },
    { title: "Documentation Hub & Getting Started", path: "docs/index.html", section: "Docs", tags: "docs hub install github actions cmake ninja cargo rustc_wrapper init doctor quick start" },
    { title: "High-Performance CI Playbook", path: "docs/performance-playbook.html", section: "Playbook", tags: "dag critical path weight cpu_slots mem_mb cmd vs shell windows 2x macos 10x cost ntfs usn z7 zi chrome trace perfetto profiling" },
    { title: "Manifest Reference (fastci.json)", path: "docs/manifest-reference.html", section: "Reference", tags: "manifest json schema jobs inputs critical_inputs outputs scan_deps include_dirs lang matrix toolchain_cmd verify_inputs glob exclusions" },
    { title: "Compiler Cache, Remote CAS & Distributed", path: "docs/compiler-and-remote-cache.html", section: "Scale", tags: "fastci wrap cc direct mode link cache remote-serve http keep-alive read-only pull request dist-serve dist-worker fcia bwrap sandbox rlimit" },
    { title: "AI & Coding Agent Authoring Guide", path: "docs/ai-guide.html", section: "AI Toolkit", tags: "ai agent llm llms.txt llms-full.txt json schema invariants anti-patterns hallucinations validation loop prompts" },
    { title: "CLI & Environment Variables Reference", path: "docs/cli-reference.html", section: "Reference", tags: "cli commands run validate plan wrap remote-serve dist-serve dist-worker doctor deps hash pack unpack cache stats emit-gha bench version FASTCI_" },
    { title: "llms.txt (AI Index)", path: "llms.txt", section: "Markdown", tags: "llms.txt agent index markdown" },
    { title: "llms-full.txt (Full Single-File Reference)", path: "llms-full.txt", section: "Markdown", tags: "llms-full.txt single file full reference context" },
    { title: "fastci.schema.json (JSON Schema)", path: "schema/fastci.schema.json", section: "Schema", tags: "json schema draft 2020-12 ide autocomplete validation" }
  ];

  function buildSearchModal() {
    var modal = document.createElement("div");
    modal.className = "search-modal";
    modal.id = "fastci-search-modal";
    modal.setAttribute("role", "dialog");
    modal.setAttribute("aria-modal", "true");
    modal.setAttribute("aria-label", "Search FastCi documentation");
    modal.innerHTML =
      '<div class="search-dialog">' +
        '<div class="search-input-row">' +
          '<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2"><circle cx="11" cy="11" r="8"/><line x1="21" y1="21" x2="16.65" y2="16.65"/></svg>' +
          '<input type="search" id="fastci-search-input" placeholder="Search docs, CLI commands, fastci.json keys, AI specs..." autocomplete="off" />' +
          '<kbd style="font-size:11px;padding:1px 6px;border-radius:4px;border:1px solid var(--border);color:var(--ink-muted);">ESC</kbd>' +
        '</div>' +
        '<div class="search-results" id="fastci-search-results"></div>' +
      '</div>';
    document.body.appendChild(modal);

    var input = modal.querySelector("#fastci-search-input");
    var results = modal.querySelector("#fastci-search-results");

    function render(q) {
      var terms = (q || "").trim().toLowerCase().split(/\s+/).filter(Boolean);
      var matches = SEARCH_INDEX.filter(function (item) {
        if (terms.length === 0) return true;
        var hay = (item.title + " " + item.section + " " + item.tags).toLowerCase();
        return terms.every(function (t) { return hay.indexOf(t) !== -1; });
      });
      if (matches.length === 0) {
        results.innerHTML = '<div class="search-empty">No matching documentation topics found.</div>';
        return;
      }
      results.innerHTML = matches.map(function (m) {
        return '<a class="search-item" href="' + ROOT_PREFIX + m.path + '">' +
          '<em>' + m.section + '</em>' +
          '<strong>' + m.title + '</strong>' +
          '<span>' + m.tags.split(" ").slice(0, 8).join(" · ") + '</span>' +
        '</a>';
      }).join("");
    }

    function openModal() {
      modal.classList.add("open");
      render(input.value);
      setTimeout(function () { input.focus(); input.select(); }, 15);
    }
    function closeModal() { modal.classList.remove("open"); }

    modal.addEventListener("click", function (e) { if (e.target === modal) closeModal(); });
    input.addEventListener("input", function () { render(input.value); });
    document.addEventListener("keydown", function (e) {
      if ((e.ctrlKey || e.metaKey) && e.key.toLowerCase() === "k") {
        e.preventDefault();
        if (modal.classList.contains("open")) closeModal(); else openModal();
      } else if (e.key === "/" && !/INPUT|TEXTAREA/.test(document.activeElement.tagName)) {
        e.preventDefault();
        openModal();
      } else if (e.key === "Escape" && modal.classList.contains("open")) {
        closeModal();
      }
    });

    document.querySelectorAll("[data-search-open]").forEach(function (btn) {
      btn.addEventListener("click", openModal);
    });
  }

  /* 3. Wrap all <pre> blocks in clean code windows with header bar + Copy button */
  function decorateCodeBlocks() {
    document.querySelectorAll("pre").forEach(function (pre) {
      if (pre.parentElement && pre.parentElement.classList.contains("code-block")) return;
      var label = pre.getAttribute("data-label") || "Terminal";
      var wrap = document.createElement("div");
      wrap.className = "code-block";

      var head = document.createElement("div");
      head.className = "code-head";
      head.innerHTML = '<span class="code-label"></span><button type="button" class="copy-btn">Copy</button>';
      head.querySelector(".code-label").textContent = label;

      var btn = head.querySelector(".copy-btn");
      btn.addEventListener("click", function () {
        var text = pre.innerText || pre.textContent || "";
        if (navigator.clipboard && navigator.clipboard.writeText) {
          navigator.clipboard.writeText(text).then(function () {
            btn.textContent = "Copied";
            btn.classList.add("copied");
            setTimeout(function () { btn.textContent = "Copy"; btn.classList.remove("copied"); }, 1500);
          }).catch(function () {});
        }
      });

      pre.parentNode.insertBefore(wrap, pre);
      wrap.appendChild(head);
      wrap.appendChild(pre);
    });
  }

  /* 4. Interactive Tabs */
  function initTabs() {
    document.querySelectorAll("[data-tabs]").forEach(function (root) {
      var group = root.getAttribute("data-tabs");
      var buttons = root.querySelectorAll("[data-tab]");
      var panes = root.querySelectorAll("[data-pane]");
      if (group) {
        buttons = root.querySelectorAll("[data-tab-group='" + group + "']");
        panes = root.querySelectorAll("[data-pane-group='" + group + "']");
      }
      buttons.forEach(function (btn) {
        btn.addEventListener("click", function () {
          var id = btn.getAttribute("data-tab");
          buttons.forEach(function (b) { b.setAttribute("aria-selected", b === btn ? "true" : "false"); });
          panes.forEach(function (p) { p.classList.toggle("active", p.getAttribute("data-pane") === id); });
        });
      });
    });
  }

  /* 5. Copy Current Docs Page as Clean Markdown (for AI assistants) */
  function initCopyMarkdown() {
    var btn = document.querySelector("[data-copy-md]");
    var main = document.querySelector(".docs-main");
    if (!btn || !main) return;
    btn.addEventListener("click", function () {
      var lines = [];
      main.querySelectorAll("h1, h2, h3, p, li, pre").forEach(function (el) {
        if (el.closest(".docs-pager") || el.closest(".docs-meta-bar") || el.closest(".breadcrumb")) return;
        var tag = el.tagName;
        if (tag === "H1") lines.push("# " + el.innerText.trim() + "\n");
        else if (tag === "H2") lines.push("\n## " + el.innerText.trim() + "\n");
        else if (tag === "H3") lines.push("\n### " + el.innerText.trim() + "\n");
        else if (tag === "P" && !el.closest("li") && !el.closest("td")) lines.push(el.innerText.trim() + "\n");
        else if (tag === "LI") lines.push("- " + el.innerText.trim());
        else if (tag === "PRE") lines.push("\n```\n" + el.innerText.trim() + "\n```\n");
      });
      var md = lines.join("\n").replace(/\n{3,}/g, "\n\n").trim();
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(md).then(function () {
          var prev = btn.textContent;
          btn.textContent = "Copied Markdown";
          setTimeout(function () { btn.textContent = prev; }, 1600);
        }).catch(function () {});
      }
    });
  }

  /* 6. Mobile Sidebar & Scroll TOC Spy */
  function initMobileMenu() {
    var btn = document.querySelector("[data-menu-toggle]");
    var sidebar = document.querySelector(".docs-sidebar") || document.querySelector(".nav-links");
    if (!btn || !sidebar) return;
    btn.addEventListener("click", function () {
      var open = sidebar.classList.toggle("open");
      btn.setAttribute("aria-expanded", open ? "true" : "false");
    });
    sidebar.addEventListener("click", function (e) {
      if (!e.target.closest("a")) return;
      sidebar.classList.remove("open");
      btn.setAttribute("aria-expanded", "false");
    });
  }

  function initTocSpy() {
    var tocLinks = Array.prototype.slice.call(document.querySelectorAll(".docs-toc a[href^='#']"));
    if (!tocLinks.length) return;
    var headings = tocLinks.map(function (a) {
      return document.getElementById(a.getAttribute("href").slice(1));
    }).filter(Boolean);

    function onScroll() {
      var y = window.scrollY + 96;
      var current = headings[0];
      for (var i = 0; i < headings.length; i++) {
        if (headings[i].offsetTop <= y) current = headings[i];
      }
      tocLinks.forEach(function (a) {
        a.classList.toggle("active", current && a.getAttribute("href") === "#" + current.id);
      });
    }
    window.addEventListener("scroll", onScroll, { passive: true });
    onScroll();
  }

  document.addEventListener("DOMContentLoaded", function () {
    var themeBtn = document.querySelector("[data-theme-toggle]");
    updateThemeButton(themeBtn);
    if (themeBtn) {
      themeBtn.addEventListener("click", function () {
        var next = document.documentElement.getAttribute("data-theme") === "dark" ? "light" : "dark";
        document.documentElement.setAttribute("data-theme", next);
        try { localStorage.setItem("fastci-theme-v2", next); } catch (e) {}
        updateThemeButton(themeBtn);
      });
    }
    buildSearchModal();
    decorateCodeBlocks();
    initTabs();
    initCopyMarkdown();
    initMobileMenu();
    initTocSpy();
  });
})();
