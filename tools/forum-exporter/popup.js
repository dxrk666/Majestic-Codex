/* Majestic Codex — 1-Click Forum Exporter (Manifest V3)
 * Runs strictly on the user's open forum.majestic-rp.ru thread in their active browser session,
 * extracts OP (thread starter) posts across all thread pages, compresses via native gzip,
 * and dispatches GitHub Actions sync-laws.yml using a local Fine-Grained PAT.
 */

const DIRECT_DISPATCH_MAX_B64 = 56000;

const elThreadBadge = document.getElementById("threadBadge");
const elThreadInfo = document.getElementById("threadInfo");
const elServerInput = document.getElementById("serverInput");
const elCodeSelect = document.getElementById("codeSelect");
const elRepoInput = document.getElementById("repoInput");
const elTokenInput = document.getElementById("tokenInput");
const elSettingsDetails = document.getElementById("settingsDetails");
const elSaveSettingsBtn = document.getElementById("saveSettingsBtn");
const elExportBtn = document.getElementById("exportBtn");
const elStatusBox = document.getElementById("statusBox");
const elLinksBox = document.getElementById("linksBox");

let activeTab = null;
let detectedThreadId = null;
let detectedBaseUrl = "";

function setStatus(text, kind = "") {
  elStatusBox.textContent = text;
  elStatusBox.className = "status" + (kind ? ` ${kind}` : "");
}

function setLinks(repo) {
  elLinksBox.innerHTML = "";
  const actionsUrl = `https://github.com/${repo}/actions/workflows/sync-laws.yml`;
  const prsUrl = `https://github.com/${repo}/pulls`;

  const a1 = document.createElement("a");
  a1.href = actionsUrl;
  a1.target = "_blank";
  a1.rel = "noopener noreferrer";
  a1.textContent = "Открыть GitHub Actions ↗";

  const a2 = document.createElement("a");
  a2.href = prsUrl;
  a2.target = "_blank";
  a2.rel = "noopener noreferrer";
  a2.textContent = "Открыть Pull Requests ↗";

  elLinksBox.appendChild(a1);
  elLinksBox.appendChild(a2);
  elLinksBox.className = "links";
}

function parseThreadUrl(rawUrl) {
  try {
    const u = new URL(rawUrl);
    if (u.hostname !== "forum.majestic-rp.ru") return null;
    const m = u.pathname.match(/^(\/threads\/[^/]*?\.(\d+))(?:\/page-\d+)?\/?/);
    if (!m) return null;
    return {
      threadId: m[2],
      baseUrl: `${u.origin}${m[1]}/`
    };
  } catch {
    return null;
  }
}

async function gzipToBase64(text) {
  const bytes = new TextEncoder().encode(text);
  const cs = new CompressionStream("gzip");
  const writer = cs.writable.getWriter();
  writer.write(bytes);
  writer.close();
  const compressed = new Uint8Array(await new Response(cs.readable).arrayBuffer());

  // Chunked binary -> base64 to avoid call-stack limits on large buffers
  let binary = "";
  const chunk = 0x8000;
  for (let i = 0; i < compressed.length; i += chunk) {
    binary += String.fromCharCode(...compressed.subarray(i, i + chunk));
  }
  return btoa(binary);
}

// Executed inside the active forum.majestic-rp.ru tab using the user's current browser session
async function collectAllOpPostsInPage(baseThreadUrl) {
  const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));

  function cleanBbWrapperHtml(bbEl) {
    const clone = bbEl.cloneNode(true);
    clone.querySelectorAll("script, style, noscript, template, svg, .bbCodeBlock-expandLink").forEach((n) => n.remove());
    clone.querySelectorAll("blockquote.bbCodeBlock--quote[data-quote]").forEach((n) => n.remove());
    // Strip purely decorative inline style attributes to shrink gzipped payload cleanly
    clone.querySelectorAll("[style]").forEach((el) => el.removeAttribute("style"));
    // Unwrap decorative <span> tags with no meaningful attributes
    let unwrapped = true;
    while (unwrapped) {
      unwrapped = false;
      clone.querySelectorAll("span").forEach((sp) => {
        if (sp.attributes.length === 0) {
          sp.replaceWith(...sp.childNodes);
          unwrapped = true;
        }
      });
    }
    return clone.innerHTML;
  }

  function extractPostsFromDocument(doc, pageNum) {
    const articles = doc.querySelectorAll('article.message--post, article.message[data-content^="post-"]');
    const seen = new Set();
    const out = [];
    for (const art of articles) {
      const postId = art.getAttribute("data-content") || art.id || `p${pageNum}-${out.length + 1}`;
      if (seen.has(postId)) continue;
      seen.add(postId);

      let author = (art.getAttribute("data-author") || "").trim();
      let userId = "";
      const userLink = art.querySelector(
        ".message-userDetails a[data-user-id], .message-name a[data-user-id], .message-avatar a[data-user-id]"
      );
      if (userLink) {
        userId = (userLink.getAttribute("data-user-id") || "").trim();
        if (!author) author = (userLink.textContent || "").trim();
      }

      const bb = art.querySelector(".message-body .bbWrapper") || art.querySelector(".bbWrapper");
      if (!bb) continue;

      const timeEl = art.querySelector(".message-attribution time[datetime]");
      const editEl = art.querySelector(".message-lastEdit time[datetime]");

      out.push({
        page_num: pageNum,
        post_id: postId,
        author,
        user_id: userId,
        timestamp: timeEl ? timeEl.getAttribute("datetime") || "" : "",
        last_edit: editEl ? editEl.getAttribute("datetime") || "" : "",
        html: cleanBbWrapperHtml(bb)
      });
    }
    return out;
  }

  function detectMaxPage(doc) {
    let maxPage = 1;
    doc.querySelectorAll('a[href*="/page-"]').forEach((a) => {
      const m = (a.getAttribute("href") || "").match(/\/page-(\d+)/);
      if (m) {
        const n = parseInt(m[1], 10);
        if (Number.isFinite(n) && n > maxPage) maxPage = n;
      }
    });
    return maxPage;
  }

  async function fetchDocument(url) {
    const resp = await fetch(url, { credentials: "include" });
    if (!resp.ok) {
      throw new Error(`HTTP ${resp.status} при загрузке ${url}`);
    }
    const text = await resp.text();
    const doc = new DOMParser().parseFromString(text, "text/html");
    const hasPosts = doc.querySelector(".message-body .bbWrapper, .bbWrapper");
    if (!hasPosts) {
      throw new Error(`На странице ${url} не найдены посты XenForo (возможно, требуется обновить вкладку).`);
    }
    return doc;
  }

  // Always start from page 1 so we identify the exact Thread Starter (OP)
  const isPage1 = !/\/page-([2-9]|\d{2,})/.test(window.location.pathname);
  const page1Doc = isPage1 ? document : await fetchDocument(baseThreadUrl);
  const maxPage = detectMaxPage(page1Doc);

  const allPosts = [];
  allPosts.push(...extractPostsFromDocument(page1Doc, 1));

  for (let p = 2; p <= maxPage; p++) {
    await sleep(350);
    const pageUrl = `${baseThreadUrl}page-${p}`;
    const doc = await fetchDocument(pageUrl);
    allPosts.push(...extractPostsFromDocument(doc, p));
  }

  if (allPosts.length === 0) {
    throw new Error("Не найдено ни одного поста на странице темы.");
  }

  const first = allPosts[0];
  const opUserId = first.user_id;
  const opAuthor = first.author.toLowerCase();

  const opPosts = allPosts.filter((post, idx) => {
    if (opUserId && post.user_id) return post.user_id === opUserId;
    if (opAuthor && post.author) return post.author.toLowerCase() === opAuthor;
    return idx === 0;
  });

  return {
    opAuthor: first.author,
    opUserId,
    totalPages: maxPage,
    totalPosts: allPosts.length,
    opPosts
  };
}

async function githubFetch(url, token, options = {}) {
  const resp = await fetch(url, {
    ...options,
    headers: {
      "Accept": "application/vnd.github+json",
      "Authorization": `Bearer ${token}`,
      "X-GitHub-Api-Version": "2022-11-28",
      "Content-Type": "application/json",
      ...(options.headers || {})
    }
  });
  if (!resp.ok) {
    const body = await resp.text().catch(() => "");
    throw new Error(`GitHub API ${resp.status}: ${body.slice(0, 220)}`);
  }
  if (resp.status === 204) return null;
  return resp.json();
}

async function uploadToStagingBranch(repo, token, server, code, gzB64) {
  const repoInfo = await githubFetch(`https://api.github.com/repos/${repo}`, token);
  const defaultBranch = repoInfo.default_branch || "main";
  const refInfo = await githubFetch(
    `https://api.github.com/repos/${repo}/git/ref/heads/${defaultBranch}`,
    token
  );
  const baseSha = refInfo.object.sha;

  const stamp = Date.now();
  const stagingBranch = `sync-staging/${server}-${code.toLowerCase()}-${stamp}`;
  const stagingPath = ".sync_staging/payload.json.gz";

  await githubFetch(`https://api.github.com/repos/${repo}/git/refs`, token, {
    method: "POST",
    body: JSON.stringify({
      ref: `refs/heads/${stagingBranch}`,
      sha: baseSha
    })
  });

  await githubFetch(`https://api.github.com/repos/${repo}/contents/${stagingPath}`, token, {
    method: "PUT",
    body: JSON.stringify({
      message: `chore(sync): staging payload for ${server}/${code}`,
      content: gzB64,
      branch: stagingBranch
    })
  });

  return { stagingBranch, stagingPath };
}

async function initPopup() {
  const cfgResp = await fetch(chrome.runtime.getURL("threads_config.json"));
  const threadsCfg = await cfgResp.json();

  const stored = await chrome.storage.local.get(["githubRepo", "githubToken"]);
  elRepoInput.value = stored.githubRepo || threadsCfg.default_repo || "dxrk666/Majestic-Codex";
  elTokenInput.value = stored.githubToken || "";

  if (!stored.githubToken) {
    elSettingsDetails.open = true;
  }

  const tabs = await chrome.tabs.query({ active: true, currentWindow: true });
  activeTab = tabs[0] || null;

  const parsed = activeTab && activeTab.url ? parseThreadUrl(activeTab.url) : null;
  if (!parsed) {
    elThreadBadge.textContent = "Не форум";
    elThreadInfo.textContent = "Откройте тему закона на forum.majestic-rp.ru/threads/...";
    elExportBtn.disabled = true;
    return;
  }

  detectedThreadId = parsed.threadId;
  detectedBaseUrl = parsed.baseUrl;

  const known = threadsCfg.threads[detectedThreadId];
  if (known) {
    elThreadBadge.textContent = `${known.server_name} • ${known.code}`;
    elThreadBadge.classList.add("ok");
    elThreadInfo.textContent = `${known.code_name} (thread #${detectedThreadId})`;
    elServerInput.value = known.server;
    elCodeSelect.value = known.code;
  } else {
    elThreadBadge.textContent = `thread #${detectedThreadId}`;
    elThreadInfo.textContent = "Тема не найдена в threads_config.json — выберите сервер и кодекс вручную.";
    elServerInput.value = "los-angeles";
  }

  elExportBtn.disabled = false;
}

elSaveSettingsBtn.addEventListener("click", async () => {
  const repo = elRepoInput.value.trim();
  const token = elTokenInput.value.trim();
  if (!/^[^/\s]+\/[^/\s]+$/.test(repo)) {
    setStatus("Укажите репозиторий в формате owner/repo.", "err");
    return;
  }
  await chrome.storage.local.set({ githubRepo: repo, githubToken: token });
  setStatus("Настройки сохранены локально в chrome.storage.local.", "ok");
});

elExportBtn.addEventListener("click", async () => {
  const repo = elRepoInput.value.trim();
  const token = elTokenInput.value.trim();
  const server = elServerInput.value.trim();
  const code = elCodeSelect.value.trim().toUpperCase();

  if (!activeTab || !detectedBaseUrl) {
    setStatus("Сначала откройте тему кодекса на forum.majestic-rp.ru.", "err");
    return;
  }
  if (!/^[^/\s]+\/[^/\s]+$/.test(repo)) {
    setStatus("Укажите корректный репозиторий (owner/repo) в настройках.", "err");
    elSettingsDetails.open = true;
    return;
  }
  if (!token) {
    setStatus("Введите Fine-Grained PAT в настройках GitHub.", "err");
    elSettingsDetails.open = true;
    return;
  }
  if (!/^[a-z0-9-]+$/.test(server)) {
    setStatus("Некорректный ID сервера (ожидается, например, los-angeles).", "err");
    return;
  }

  await chrome.storage.local.set({ githubRepo: repo, githubToken: token });
  elExportBtn.disabled = true;
  elLinksBox.className = "links hidden";

  try {
    setStatus("1/3 Сбор постов автора темы (ТС) со всех страниц...");
    const execResults = await chrome.scripting.executeScript({
      target: { tabId: activeTab.id },
      func: collectAllOpPostsInPage,
      args: [detectedBaseUrl]
    });

    const data = execResults?.[0]?.result;
    if (!data || !data.opPosts || data.opPosts.length === 0) {
      throw new Error("Не удалось извлечь посты автора темы.");
    }

    setStatus(
      `2/3 Сжатие ${data.opPosts.length} пост(ов) ТС (${data.totalPages} стр., автор: ${data.opAuthor})...`
    );
    const jsonStr = JSON.stringify(data.opPosts);
    const gzB64 = await gzipToBase64(jsonStr);

    let clientPayload = {
      server,
      code,
      thread_id: detectedThreadId,
      source_url: detectedBaseUrl
    };

    if (gzB64.length <= DIRECT_DISPATCH_MAX_B64) {
      setStatus(`3/3 Отправка в GitHub Actions (${Math.round(gzB64.length / 1024)} КБ)...`);
      clientPayload.pages_gzip_b64 = gzB64;
    } else {
      setStatus(
        `3/3 Большой кодекс (${Math.round(gzB64.length / 1024)} КБ) — загрузка во временную ветку и запуск Actions...`
      );
      const { stagingBranch, stagingPath } = await uploadToStagingBranch(
        repo,
        token,
        server,
        code,
        gzB64
      );
      clientPayload.staging_branch = stagingBranch;
      clientPayload.staging_path = stagingPath;
    }

    await githubFetch(`https://api.github.com/repos/${repo}/dispatches`, token, {
      method: "POST",
      body: JSON.stringify({
        event_type: "sync-laws",
        client_payload: clientPayload
      })
    });

    setStatus(
      `Готово! Отправлено ${data.opPosts.length} пост(ов) ТС (${server} / ${code}).\n` +
        `GitHub Actions соберёт JSON, прогонит тесты и откроет Pull Request с diff статей.`,
      "ok"
    );
    setLinks(repo);
  } catch (err) {
    setStatus(`Ошибка: ${err?.message || String(err)}`, "err");
  } finally {
    elExportBtn.disabled = false;
  }
});

initPopup().catch((err) => {
  setStatus(`Ошибка инициализации: ${err?.message || String(err)}`, "err");
});
