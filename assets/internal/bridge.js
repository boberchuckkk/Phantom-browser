(function () {
  var listeners = {};

  function on(name, handler) {
    if (!listeners[name]) {
      listeners[name] = [];
    }
    listeners[name].push(handler);
  }

  function emit(name, payload) {
    (listeners[name] || []).forEach(function (handler) {
      try {
        handler(payload);
      } catch (_error) {}
    });
  }

  function invoke(cmd, payload) {
    return new Promise(function (resolve, reject) {
      window.cefQuery({
        request: JSON.stringify(Object.assign({ cmd: cmd }, payload || {})),
        persistent: false,
        onSuccess: function (response) {
          try {
            var parsed = JSON.parse(response || '{}');
            resolve(parsed.data !== undefined ? parsed.data : parsed);
          } catch (error) {
            reject(error);
          }
        },
        onFailure: function (_code, message) {
          reject(new Error(message || 'Native call failed'));
        }
      });
    });
  }

  async function cfg() {
    return invoke('getSettings');
  }

  async function setCfg(patch) {
    var current = await cfg();
    var values = Object.assign({}, current || {}, patch || {});
    var next = await invoke('saveSettings', { values: values });
    emit('cfg', next);
    return next;
  }

  function mapFeedCountry(country) {
    var raw = String(country || '').trim().toUpperCase();
    if (!raw) {
      var locale = String((navigator.language || 'en-US')).toUpperCase();
      var parts = locale.split('-');
      raw = parts[1] || 'US';
    }
    if (raw === 'RU') return { hl: 'ru', gl: 'RU', ceid: 'RU:ru' };
    if (raw === 'GB') return { hl: 'en-GB', gl: 'GB', ceid: 'GB:en' };
    if (raw === 'DE') return { hl: 'de', gl: 'DE', ceid: 'DE:de' };
    return { hl: 'en-US', gl: raw || 'US', ceid: (raw || 'US') + ':en' };
  }

  async function news(country) {
    return invoke('getNews', { country: String(country || '') });
  }

  async function region() {
    var current = await cfg();
    if (current && current.newsCountry) {
      return { country: String(current.newsCountry).toUpperCase(), city: '', region: '' };
    }
    var locale = String((navigator.language || 'en-US')).toUpperCase();
    var parts = locale.split('-');
    return { country: parts[1] || 'US', city: '', region: '' };
  }

  async function meta() {
    return invoke('getMeta');
  }

  async function ver() {
    var info = await invoke('getWhereis');
    return info.version || '';
  }

  function copyText(value) {
    var text = String(value || '');
    if (!text) {
      return Promise.resolve(false);
    }
    if (navigator.clipboard && navigator.clipboard.writeText) {
      return navigator.clipboard.writeText(text).then(function () { return true; }).catch(function () {
        return false;
      });
    }
    return new Promise(function (resolve) {
      try {
        var area = document.createElement('textarea');
        area.value = text;
        area.setAttribute('readonly', 'readonly');
        area.style.position = 'fixed';
        area.style.opacity = '0';
        document.body.appendChild(area);
        area.select();
        var ok = document.execCommand('copy');
        document.body.removeChild(area);
        resolve(!!ok);
      } catch (_error) {
        resolve(false);
      }
    });
  }

  function resolveLang(raw) {
    var value = String(raw || document.documentElement.lang || navigator.language || 'en').toLowerCase();
    if (value.indexOf('pt-br') === 0) return 'pt-BR';
    if (value.indexOf('zh') === 0) return 'zh-CN';
    if (value.indexOf('ru') === 0) return 'ru';
    if (value.indexOf('es') === 0) return 'es';
    if (value.indexOf('fr') === 0) return 'fr';
    if (value.indexOf('de') === 0) return 'de';
    if (value.indexOf('it') === 0) return 'it';
    if (value.indexOf('ar') === 0) return 'ar';
    if (value.indexOf('hi') === 0) return 'hi';
    if (value.indexOf('ja') === 0) return 'ja';
    if (value.indexOf('ko') === 0) return 'ko';
    return 'en';
  }

  function menuText(key) {
    var dicts = {
      en: { newTab: 'New Tab', reload: 'Reload', copyPage: 'Copy Page Address', openSettings: 'Open Settings', openLink: 'Open Link in New Tab', copyLink: 'Copy Link Address', openImage: 'Open Image in New Tab', copyImage: 'Copy Image Address', copySelection: 'Copy Selection' },
      ru: { newTab: 'Новая вкладка', reload: 'Обновить', copyPage: 'Копировать адрес страницы', openSettings: 'Открыть настройки', openLink: 'Открыть ссылку в новой вкладке', copyLink: 'Копировать адрес ссылки', openImage: 'Открыть изображение в новой вкладке', copyImage: 'Копировать адрес изображения', copySelection: 'Копировать выделение' },
      es: { newTab: 'Nueva pestaña', reload: 'Recargar', copyPage: 'Copiar dirección de la página', openSettings: 'Abrir ajustes', openLink: 'Abrir enlace en nueva pestaña', copyLink: 'Copiar dirección del enlace', openImage: 'Abrir imagen en nueva pestaña', copyImage: 'Copiar dirección de la imagen', copySelection: 'Copiar selección' },
      fr: { newTab: 'Nouvel onglet', reload: 'Actualiser', copyPage: 'Copier l’adresse de la page', openSettings: 'Ouvrir les paramètres', openLink: 'Ouvrir le lien dans un nouvel onglet', copyLink: 'Copier l’adresse du lien', openImage: 'Ouvrir l’image dans un nouvel onglet', copyImage: 'Copier l’adresse de l’image', copySelection: 'Copier la sélection' },
      de: { newTab: 'Neuer Tab', reload: 'Neu laden', copyPage: 'Seitenadresse kopieren', openSettings: 'Einstellungen öffnen', openLink: 'Link in neuem Tab öffnen', copyLink: 'Linkadresse kopieren', openImage: 'Bild in neuem Tab öffnen', copyImage: 'Bildadresse kopieren', copySelection: 'Auswahl kopieren' },
      'pt-BR': { newTab: 'Nova guia', reload: 'Recarregar', copyPage: 'Copiar endereço da página', openSettings: 'Abrir configurações', openLink: 'Abrir link em nova guia', copyLink: 'Copiar endereço do link', openImage: 'Abrir imagem em nova guia', copyImage: 'Copiar endereço da imagem', copySelection: 'Copiar seleção' },
      it: { newTab: 'Nuova scheda', reload: 'Ricarica', copyPage: 'Copia indirizzo della pagina', openSettings: 'Apri impostazioni', openLink: 'Apri link in una nuova scheda', copyLink: 'Copia indirizzo del link', openImage: 'Apri immagine in una nuova scheda', copyImage: 'Copia indirizzo dell’immagine', copySelection: 'Copia selezione' },
      ar: { newTab: 'علامة تبويب جديدة', reload: 'إعادة تحميل', copyPage: 'نسخ عنوان الصفحة', openSettings: 'فتح الإعدادات', openLink: 'فتح الرابط في علامة تبويب جديدة', copyLink: 'نسخ عنوان الرابط', openImage: 'فتح الصورة في علامة تبويب جديدة', copyImage: 'نسخ عنوان الصورة', copySelection: 'نسخ التحديد' },
      hi: { newTab: 'नया टैब', reload: 'रीलोड', copyPage: 'पेज पता कॉपी करें', openSettings: 'सेटिंग्स खोलें', openLink: 'लिंक नए टैब में खोलें', copyLink: 'लिंक पता कॉपी करें', openImage: 'चित्र नए टैब में खोलें', copyImage: 'चित्र पता कॉपी करें', copySelection: 'चयन कॉपी करें' },
      'zh-CN': { newTab: '新标签页', reload: '重新加载', copyPage: '复制页面地址', openSettings: '打开设置', openLink: '在新标签页中打开链接', copyLink: '复制链接地址', openImage: '在新标签页中打开图片', copyImage: '复制图片地址', copySelection: '复制所选内容' },
      ja: { newTab: '新しいタブ', reload: '再読み込み', copyPage: 'ページのアドレスをコピー', openSettings: '設定を開く', openLink: 'リンクを新しいタブで開く', copyLink: 'リンクのアドレスをコピー', openImage: '画像を新しいタブで開く', copyImage: '画像のアドレスをコピー', copySelection: '選択範囲をコピー' },
      ko: { newTab: '새 탭', reload: '새로고침', copyPage: '페이지 주소 복사', openSettings: '설정 열기', openLink: '링크를 새 탭에서 열기', copyLink: '링크 주소 복사', openImage: '이미지를 새 탭에서 열기', copyImage: '이미지 주소 복사', copySelection: '선택 항목 복사' }
    };
    var lang = resolveLang();
    return (dicts[lang] && dicts[lang][key]) || dicts.en[key] || key;
  }

  function installContextMenu() {
    if (!document || !document.body || document.getElementById('phantom-context-menu')) {
      return;
    }

    var style = document.createElement('style');
    style.textContent =
      '#phantom-context-menu{position:fixed;z-index:99999;min-width:220px;padding:8px;border-radius:16px;border:1px solid rgba(255,255,255,.1);background:rgba(12,17,24,.97);box-shadow:0 20px 50px rgba(0,0,0,.35);backdrop-filter:blur(14px);display:none}' +
      '#phantom-context-menu.show{display:block}' +
      '#phantom-context-menu .pcm-item{width:100%;display:flex;align-items:center;justify-content:space-between;gap:12px;height:38px;padding:0 12px;border:none;border-radius:12px;background:transparent;color:rgba(255,255,255,.9);font:600 13px \"Segoe UI\",system-ui,sans-serif;cursor:pointer;text-align:left}' +
      '#phantom-context-menu .pcm-item:hover{background:rgba(255,255,255,.06)}' +
      '#phantom-context-menu .pcm-item.secondary{color:rgba(255,255,255,.62)}' +
      '#phantom-context-menu .pcm-sep{height:1px;margin:6px 4px;background:rgba(255,255,255,.08)}';
    document.head.appendChild(style);

    var menu = document.createElement('div');
    menu.id = 'phantom-context-menu';
    document.body.appendChild(menu);

    var currentState = null;

    function hideMenu() {
      menu.classList.remove('show');
      menu.innerHTML = '';
      currentState = null;
    }

    function addItem(label, action, muted) {
      var button = document.createElement('button');
      button.type = 'button';
      button.className = 'pcm-item' + (muted ? ' secondary' : '');
      button.textContent = label;
      button.addEventListener('click', function () {
        hideMenu();
        action();
      });
      menu.appendChild(button);
    }

    function addSeparator() {
      var sep = document.createElement('div');
      sep.className = 'pcm-sep';
      menu.appendChild(sep);
    }

    document.addEventListener('contextmenu', function (event) {
      var link = event.target && event.target.closest ? event.target.closest('a[href]') : null;
      var image = event.target && event.target.closest ? event.target.closest('img[src]') : null;
      var selection = String(window.getSelection ? window.getSelection().toString() : '').trim();
      currentState = {
        href: link ? link.getAttribute('href') : '',
        src: image ? image.getAttribute('src') : '',
        selection: selection
      };

      menu.innerHTML = '';
      addItem(menuText('newTab'), function () { P.openTab('phantom://newtab'); });
      addItem(menuText('reload'), function () { window.location.reload(); });
      addItem(menuText('copyPage'), function () { copyText(window.location.href); }, true);
      addItem(menuText('openSettings'), function () { P.go('phantom://settings'); }, true);

      if (currentState.href) {
        addSeparator();
        addItem(menuText('openLink'), function () { P.openTab(currentState.href); });
        addItem(menuText('copyLink'), function () { copyText(currentState.href); }, true);
      }

      if (currentState.src) {
        addSeparator();
        addItem(menuText('openImage'), function () { P.openTab(currentState.src); });
        addItem(menuText('copyImage'), function () { copyText(currentState.src); }, true);
      }

      if (currentState.selection) {
        addSeparator();
        addItem(menuText('copySelection'), function () { copyText(currentState.selection); });
      }

      event.preventDefault();
      var left = event.clientX;
      var top = event.clientY;
      menu.style.left = left + 'px';
      menu.style.top = top + 'px';
      menu.classList.add('show');
      var rect = menu.getBoundingClientRect();
      if (rect.right > window.innerWidth - 8) {
        menu.style.left = Math.max(8, window.innerWidth - rect.width - 8) + 'px';
      }
      if (rect.bottom > window.innerHeight - 8) {
        menu.style.top = Math.max(8, window.innerHeight - rect.height - 8) + 'px';
      }
    });

    window.addEventListener('blur', hideMenu);
    window.addEventListener('resize', hideMenu);
    document.addEventListener('scroll', hideMenu, true);
    document.addEventListener('click', function (event) {
      if (!menu.contains(event.target)) {
        hideMenu();
      }
    });
    document.addEventListener('keydown', function (event) {
      if (event.key === 'Escape') {
        hideMenu();
      }
    });
  }

  var P = {
    on: on,
    cfg: cfg,
    setCfg: setCfg,
    sdSet: function (enabled) { return setCfg({ selfDestruct: !!enabled }); },
    go: function (url) { return invoke('navigate', { url: url }); },
    openTab: function (url) { return invoke('openTab', { url: url }); },
    bms: async function () { var result = await invoke('getBookmarks'); return result.items || []; },
    addBm: function (item) { return invoke('addBookmark', { title: item.title || item.url || '', url: item.url || '' }); },
    delBm: function (url) { return invoke('removeBookmark', { url: url }); },
    whereis: function () { return invoke('getWhereis'); },
    openPath: function (path) { return invoke('openPath', { path: path }); },
    panic: function () { return invoke('panic'); },
    secTest: function () { return invoke('secTest'); },
    news: news,
    region: region,
    meta: meta,
    updates: function (force) { return invoke('checkUpdates', { force: !!force }); },
    ver: ver,
    frDone: function () { return invoke('completeOnboarding'); },
    ackVersion: function () { return invoke('ackVersion'); },
    openExternal: function (url) { return invoke('openExternal', { url: url }); }
  };

  window.Phantom = {
    invoke: invoke,
    go: P.go,
    openTab: P.openTab
  };
  window.P = P;

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', installContextMenu, { once: true });
  } else {
    installContextMenu();
  }
})();
