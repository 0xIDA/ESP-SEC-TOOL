(function() {
  'use strict';

  // --- WebSocket ---
  var ws = null;
  var wsReconnectTimer = null;
  var wsConnected = false;
  var pollTimer = null;

  function connectWs() {
    var proto = location.protocol === 'https:' ? 'wss:' : 'ws:';
    ws = new WebSocket(proto + '//' + location.host + '/ws');

    ws.onopen = function() {
      wsConnected = true;
      document.getElementById('wsStatus').textContent = 'ONLINE';
      document.getElementById('wsStatus').className = 'status-dot status-online';
      log('sys', 'WebSocket connected');
      if (wsReconnectTimer) { clearTimeout(wsReconnectTimer); wsReconnectTimer = null; }
      // Stop polling if WS works
      if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
    };

    ws.onclose = function() {
      wsConnected = false;
      document.getElementById('wsStatus').textContent = 'OFFLINE';
      document.getElementById('wsStatus').className = 'status-dot status-offline';
      log('sys', 'WebSocket disconnected, reconnecting...');
      wsReconnectTimer = setTimeout(connectWs, 1000);
    };

    ws.onerror = function() { ws.close(); };

    ws.onmessage = function(e) {
      try {
        var msg = JSON.parse(e.data);
        handleEvent(msg);
      } catch(err) {
        console.error('Parse error:', err, e.data);
      }
    };
  }

  function sendCmd(obj) {
    var jsonStr = JSON.stringify(obj);
    if (wsConnected && ws && ws.readyState === WebSocket.OPEN) {
      ws.send(jsonStr);
      log('sys', 'CMD(WS): ' + obj.cmd + ' ' + (obj.action || ''));
    } else {
      // HTTP POST fallback
      var xhr = new XMLHttpRequest();
      xhr.open('POST', '/api/cmd', true);
      xhr.setRequestHeader('Content-Type', 'application/json');
      xhr.onload = function() {
        if (xhr.status === 200) {
          log('sys', 'CMD(HTTP): ' + obj.cmd + ' ' + (obj.action || ''));
        } else {
          log('sys', 'ERROR: HTTP cmd failed: ' + xhr.status);
        }
      };
      xhr.onerror = function() {
        log('sys', 'ERROR: HTTP cmd network error');
      };
      xhr.send(jsonStr);
    }
  }

  // --- Event Handler ---
  function handleEvent(msg) {
    if (!msg.event) return;

    switch(msg.event) {
      case 'wifi_scan_result':
        renderWifiScan(msg.aps);
        break;
      case 'ble_scan_result':
        renderBleScan(msg.devices);
        break;
      case 'scan_done':
        log('sys', 'Scan complete: ' + (msg.type || 'unknown') + (msg.error ? ' (ERROR)' : ''));
        if (msg.type === 'wifi') {
          var btn = document.getElementById('wifiScanBtn');
          btn.textContent = 'Scan'; btn.className = 'btn btn-primary';
        }
        if (msg.type === 'ble') {
          var btn2 = document.getElementById('bleScanBtn');
          btn2.textContent = 'Scan'; btn2.className = 'btn btn-primary';
        }
        break;
      case 'attack_status':
        handleAttackStatus(msg);
        break;
      default:
        console.log('Unknown event:', msg);
    }
  }

  function handleAttackStatus(msg) {
    var running = msg.status === 'running';
    var type = msg.attack || '';
    log('attack', type + ': ' + msg.status);

    if (type === 'deauth') {
      var badge = document.getElementById('deauthStatus');
      badge.className = 'badge ' + (running ? 'badge-on' : 'badge-off');
      badge.textContent = running ? 'RUNNING' : 'IDLE';
      if (running && msg.bssid) {
        document.getElementById('deauthInfo').textContent =
          'Jamming ' + msg.bssid + ' on ch ' + (msg.ch || '?');
      } else {
        document.getElementById('deauthInfo').textContent = '';
      }
    }
    if (type === 'beacon_spam') {
      var badge2 = document.getElementById('beaconStatus');
      badge2.className = 'badge ' + (running ? 'badge-on' : 'badge-off');
      badge2.textContent = running ? 'RUNNING' : 'IDLE';
      document.getElementById('beaconInfo').textContent =
        running ? 'Spamming ' + (msg.count || '?') + ' fake SSIDs' : '';
    }
    if (type === 'ble_spam') {
      var badge3 = document.getElementById('bleSpamStatus');
      badge3.className = 'badge ' + (running ? 'badge-on' : 'badge-off');
      badge3.textContent = running ? 'RUNNING' : 'IDLE';
    }
    if (type === 'ble_spoof') {
      var badge4 = document.getElementById('bleSpoofStatus');
      badge4.className = 'badge ' + (running ? 'badge-on' : 'badge-off');
      badge4.textContent = running ? 'RUNNING' : 'IDLE';
      document.getElementById('spoofInfo').textContent =
        running ? 'Spoofing ' + (msg.addr || '') : '';
    }
    if (type === 'ble_jam') {
      var badge5 = document.getElementById('bleJamStatus');
      badge5.className = 'badge ' + (running ? 'badge-on' : 'badge-off');
      badge5.textContent = running ? 'RUNNING' : 'IDLE';
      document.getElementById('jamInfo').textContent =
        running ? 'Jamming ' + (msg.addr || '') : '';
    }
  }

  // --- Render WiFi Scan Results ---
  function renderWifiScan(aps) {
    var container = document.getElementById('wifiScanTable');
    if (!aps || aps.length === 0) {
      container.innerHTML = '<div class="empty-state">No networks found</div>';
      return;
    }

    // Sort by RSSI (strongest first)
    aps.sort(function(a, b) { return b.rssi - a.rssi; });

    var html = '';
    aps.forEach(function(ap) {
      var rssiColor = ap.rssi > -50 ? '#00ff41' : ap.rssi > -70 ? '#ffcc00' : '#ff3b30';
      html += '<div class="scan-row" data-bssid="' + ap.bssid + '" data-ch="' + ap.ch + '">' +
        '<div class="scan-info">' +
          '<div class="scan-ssid">' + escapeHtml(ap.ssid) + '</div>' +
          '<div class="scan-bssid">' + ap.bssid + '</div>' +
          '<div class="scan-meta">' +
            '<span class="scan-auth">' + (ap.auth || '?') + '</span>' +
            '<span>ch ' + (ap.ch || '?') + '</span>' +
          '</div>' +
        '</div>' +
        '<div class="scan-rssi" style="color:' + rssiColor + '">' + ap.rssi + 'dBm</div>' +
        '<div class="scan-actions"><button class="scan-action-btn" onclick="selectWifiTarget(\'' + ap.bssid + '\',' + ap.ch + ')">Deauth</button></div>' +
      '</div>';
    });
    container.innerHTML = html;
  }

  // --- Render BLE Scan Results ---
  function renderBleScan(devices) {
    var container = document.getElementById('bleScanTable');
    if (!devices || devices.length === 0) {
      container.innerHTML = '<div class="empty-state">No BLE devices found</div>';
      return;
    }

    devices.sort(function(a, b) { return b.rssi - a.rssi; });

    var html = '';
    devices.forEach(function(dev) {
      var rssiColor = dev.rssi > -50 ? '#00ff41' : dev.rssi > -70 ? '#ffcc00' : '#ff3b30';
      html += '<div class="scan-row">' +
        '<div class="scan-info">' +
          '<div class="scan-ssid">' + escapeHtml(dev.name || 'Unknown') + '</div>' +
          '<div class="scan-bssid">' + dev.addr + '</div>' +
        '</div>' +
        '<div class="scan-rssi" style="color:' + rssiColor + '">' + dev.rssi + 'dBm</div>' +
        '<div class="scan-actions">' +
          '<button class="scan-action-btn" style="background:#ff9500;margin-bottom:2px;" onclick="selectBleTarget(\'' + dev.addr + '\')">Spoof</button>' +
          '<button class="scan-action-btn" onclick="selectJamTarget(\'' + dev.addr + '\')">Jam</button>' +
        '</div>' +
      '</div>';
    });
    container.innerHTML = html;
  }

  // --- Target Selection ---
  window.selectWifiTarget = function(bssid, ch) {
    document.getElementById('deauthBssid').value = bssid;
    document.getElementById('deauthChannel').value = ch;
    // Switch to the deauth card (scroll to it)
    document.getElementById('deauthBssid').scrollIntoView({ behavior: 'smooth' });
    log('wifi', 'Selected target: ' + bssid + ' ch' + ch);
  };

  window.selectBleTarget = function(addr) {
    document.getElementById('spoofAddr').value = addr;
    document.getElementById('spoofAddr').scrollIntoView({ behavior: 'smooth' });
    log('ble', 'Selected BLE target for spoof: ' + addr);
  };

  window.selectJamTarget = function(addr) {
    document.getElementById('jamAddr').value = addr;
    document.getElementById('jamAddr').scrollIntoView({ behavior: 'smooth' });
    log('ble', 'Selected BLE target for jam: ' + addr);
  };

  // --- Logging ---
  function log(type, msg) {
    var area = document.getElementById('logArea');
    var time = new Date().toLocaleTimeString();
    var entry = document.createElement('div');
    entry.className = 'log-entry';
    entry.innerHTML = '<span class="log-time">[' + time + ']</span> ' +
      '<span class="log-type log-type-' + type + '">[' + type.toUpperCase() + ']</span> ' +
      escapeHtml(msg);
    area.appendChild(entry);
    area.scrollTop = area.scrollHeight;
  }

  // --- Utility ---
  function escapeHtml(s) {
    if (!s) return '';
    return s.replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;')
            .replace(/"/g,'&quot;').replace(/'/g,'&#39;');
  }

  // --- Tab Navigation ---
  document.querySelectorAll('.tab-item').forEach(function(tab) {
    tab.addEventListener('click', function() {
      var target = this.getAttribute('data-tab');
      document.querySelectorAll('.tab-item').forEach(function(t) { t.classList.remove('active'); });
      document.querySelectorAll('.tab-content').forEach(function(c) { c.classList.remove('active'); });
      this.classList.add('active');
      document.getElementById('tab-' + target).classList.add('active');
    });
  });

  // --- Disclaimer ---
  var disclaimer = document.getElementById('disclaimer');
  if (sessionStorage.getItem('disclaimerAccepted') !== '1') {
    disclaimer.style.display = 'flex';
  } else {
    disclaimer.style.display = 'none';
  }
  document.getElementById('disclaimerBtn').addEventListener('click', function() {
    sessionStorage.setItem('disclaimerAccepted', '1');
    disclaimer.style.display = 'none';
  });

  // --- Pre-made SSID lists ---
  var PRESETS = {
    troll: [
      "Not_A_Virus", "You_Have_Been_Hacked", "Get_Better_WiFi",
      "Your_WiFi_Sucks", "404_WiFi_Not_Found", "Error_404_Network",
      "Free_Candy", "Do_Not_Connect", "Its_A_Trap", "Mooo"
    ],
    scary: [
      "FBI_Surveillance_Van", "NSA_Tracking_Unit", "CIA_Monitoring_Station",
      "Secret_Police", "Surveillance_Van_3", "Hidden_Camera_Network",
      "Black_Helicopter", "Anonymous_0x1", "Danger_WiFi_Radiation",
      "Government_Spy_Net"
    ],
    fake_free: [
      "Free_WiFi", "Free_Public_WiFi", "Free_Internet", "Free_Airport_WiFi",
      "Free_Cafe_WiFi", "Free_Mall_WiFi", "Free_Hotel_WiFi", "Free_Park_WiFi",
      "XfinityWiFi", "attwifi", "Starbucks_WiFi", "McDonalds_Free_WiFi"
    ],
    rickroll: [
      "Never_Gonna_Give_You_Up", "Never_Gonna_Let_You_Down",
      "Never_Gonna_Run_Around", "And_Desert_You",
      "Never_Gonna_Make_You_Cry", "Never_Gonna_Say_Goodbye",
      "Never_Gonna_Tell_A_Lie", "And_Hurt_You",
      "Rick_Astley", "Rickrolled"
    ],
    fbi: [
      "FBI_Surveillance_Van_1", "FBI_Surveillance_Van_2", "FBI_Surveillance_Van_3",
      "FBI_Surveillance_Van_4", "FBI_Surveillance_Van_5", "FBI_Surveillance_Van_6",
      "FBI_Surveillance_Van_7", "FBI_Surveillance_Van_8", "FBI_Surveillance_Van_9",
      "FBI_Surveillance_Van_10", "FBI_Van_Out_Front", "FBI_Parked_Outside"
    ]
  };

  window.loadPreset = function(name) {
    var list = PRESETS[name];
    if (!list) return;
    document.getElementById('beaconSsids').value = list.join('\n');
    log('wifi', 'Loaded preset: ' + name + ' (' + list.length + ' SSIDs)');
  };

  // --- Restart Button ---
  document.getElementById('restartBtn').addEventListener('click', function() {
    if (confirm('Restart the ESP32?')) {
      sendCmd({ cmd: 'restart' });
      log('sys', 'Restarting ESP32...');
    }
  });

  // --- WiFi Scan ---
  document.getElementById('wifiScanBtn').addEventListener('click', function() {
    if (this.textContent === 'Scan') {
      sendCmd({ cmd: 'wifi_scan', action: 'start' });
      this.textContent = 'Stop'; this.className = 'btn btn-danger';
      document.getElementById('wifiScanTable').innerHTML = '<div class="empty-state">Scanning... WiFi will briefly disconnect while scanning all channels</div>';
      log('wifi', 'WiFi scan started (may disconnect briefly)');
    } else {
      sendCmd({ cmd: 'wifi_scan', action: 'stop' });
      this.textContent = 'Scan'; this.className = 'btn btn-primary';
      log('wifi', 'WiFi scan stopped');
    }
  });

  // --- Deauth ---
  document.getElementById('deauthStart').addEventListener('click', function() {
    var bssid = document.getElementById('deauthBssid').value.trim();
    var ch = parseInt(document.getElementById('deauthChannel').value) || 1;
    if (!bssid || bssid.length < 17) { log('attack', 'ERROR: Invalid BSSID'); return; }
    sendCmd({ cmd: 'wifi_deauth', action: 'start', bssid: bssid, channel: ch });
    log('attack', 'Deauth started: ' + bssid + ' ch' + ch);
  });
  document.getElementById('deauthStop').addEventListener('click', function() {
    sendCmd({ cmd: 'wifi_deauth', action: 'stop' });
    log('attack', 'Deauth stopped');
  });

  // --- Beacon Spam ---
  document.getElementById('beaconStart').addEventListener('click', function() {
    var text = document.getElementById('beaconSsids').value.trim();
    if (!text) { log('attack', 'ERROR: Enter at least one SSID'); return; }
    var ssids = text.split('\n').map(function(s) { return s.trim(); }).filter(function(s) { return s.length > 0; });
    if (ssids.length === 0) { log('attack', 'ERROR: No valid SSIDs'); return; }
    sendCmd({ cmd: 'wifi_beacon_spam', action: 'start', ssids: ssids });
    log('attack', 'Beacon spam started: ' + ssids.length + ' SSIDs');
  });
  document.getElementById('beaconStop').addEventListener('click', function() {
    sendCmd({ cmd: 'wifi_beacon_spam', action: 'stop' });
    log('attack', 'Beacon spam stopped');
  });

  // --- BLE Scan ---
  document.getElementById('bleScanBtn').addEventListener('click', function() {
    if (this.textContent === 'Scan') {
      sendCmd({ cmd: 'ble_scan', action: 'start', duration: 0 });
      this.textContent = 'Stop'; this.className = 'btn btn-danger';
      document.getElementById('bleScanTable').innerHTML = '<div class="empty-state">Scanning...</div>';
      log('ble', 'BLE scan started');
    } else {
      sendCmd({ cmd: 'ble_scan', action: 'stop' });
      this.textContent = 'Scan'; this.className = 'btn btn-primary';
      log('ble', 'BLE scan stopped');
    }
  });

  // --- BLE Adv Spam ---
  document.getElementById('bleSpamStart').addEventListener('click', function() {
    sendCmd({ cmd: 'ble_adv_spam', action: 'start', count: 50 });
    log('attack', 'BLE adv spam started');
  });
  document.getElementById('bleSpamStop').addEventListener('click', function() {
    sendCmd({ cmd: 'ble_adv_spam', action: 'stop' });
    log('attack', 'BLE adv spam stopped');
  });

  // --- BLE Spoof ---
  document.getElementById('spoofStart').addEventListener('click', function() {
    var addr = document.getElementById('spoofAddr').value.trim();
    if (!addr || addr.length < 17) { log('attack', 'ERROR: Invalid BLE address'); return; }
    sendCmd({ cmd: 'ble_spoof', action: 'start', addr: addr });
    log('attack', 'BLE spoof started: ' + addr);
  });
  document.getElementById('spoofStop').addEventListener('click', function() {
    sendCmd({ cmd: 'ble_spoof', action: 'stop' });
    log('attack', 'BLE spoof stopped');
  });

  // --- BLE Jammer ---
  document.getElementById('jamStart').addEventListener('click', function() {
    var addr = document.getElementById('jamAddr').value.trim();
    if (!addr || addr.length < 17) { log('attack', 'ERROR: Invalid BLE address'); return; }
    sendCmd({ cmd: 'ble_jam', action: 'start', addr: addr });
    log('attack', 'BLE jam started: ' + addr);
  });
  document.getElementById('jamStop').addEventListener('click', function() {
    sendCmd({ cmd: 'ble_jam', action: 'stop' });
    log('attack', 'BLE jam stopped');
  });

  // --- Clear Log ---
  document.getElementById('clearLog').addEventListener('click', function() {
    document.getElementById('logArea').innerHTML = '';
  });

  // --- Init ---
  connectWs();
  log('sys', 'ESP-SEC Toolkit initialized');
  log('sys', 'Connect to WiFi: ESP-SEC-TOOL / 12345678');

  // HTTP polling - ALWAYS poll to catch cached events that were sent
  // while the phone was disconnected (e.g. during WiFi scan channel hopping)
  function startPolling() {
    if (pollTimer) clearInterval(pollTimer);
    pollTimer = setInterval(function() {
      var xhr = new XMLHttpRequest();
      xhr.open('GET', '/api/events', true);
      xhr.timeout = 2000;
      xhr.onload = function() {
        if (xhr.status === 200) {
          try {
            var events = JSON.parse(xhr.responseText);
            if (events && events.length > 0) {
              events.forEach(function(msg) { handleEvent(msg); });
            }
          } catch(e) { /* ignore parse errors */ }
        }
      };
      xhr.send();
    }, 500);  // Poll every 500ms for fast response
  }
  startPolling();
})();
