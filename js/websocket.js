var mqtt;
var reconnectTimeout = 2000;

var historyNo = 0;
var lastUID = "-";
var isLocked = false;

const rfidNames = {
  "77 97 35 02": "Wayan Giri",
  "04 0E 45 EA": "Gusalit",
  "05 81 25 1D": "Gung Rama",
};

function getNamaByUID(uid) {
  return rfidNames[uid] || "Tidak Dikenal";
}

function setLockUI(locked) {
  isLocked = locked;

  if (locked) {
    $("#lockStatus").removeClass().addClass("badge bg-warning text-dark").text("LOCKED");
    $("#lockHint").show();
    $("#open").prop("disabled", true).addClass("disabled");
    $("#close").prop("disabled", true).addClass("disabled");
  } else {
    $("#lockStatus").removeClass().addClass("badge bg-info text-dark").text("UNLOCKED");
    $("#lockHint").hide();
    $("#open").prop("disabled", false).removeClass("disabled");
    $("#close").prop("disabled", false).removeClass("disabled");
  }
}

$(document).ready(function () {
  console.log("CONFIG:", { host, port, path, useTLS, cleansession, topic_prefix, topic_sub, topic_cmd });

  MQTTconnect();

  $("#open").on("click", function () {
    if (isLocked) return alert("LOCK aktif. Klik UNLOCK dulu.");
    sendmesg(topic_cmd, "OPEN");
  });

  $("#close").on("click", function () {
    if (isLocked) return alert("LOCK aktif. Klik UNLOCK dulu.");
    sendmesg(topic_cmd, "CLOSE");
  });

  $("#lockBtn").on("click", function () {
    sendmesg(topic_cmd, "LOCK");
  });

  $("#unlockBtn").on("click", function () {
    sendmesg(topic_cmd, "UNLOCK");
  });

  $("#lockStatus").removeClass().addClass("badge bg-secondary").text("UNKNOWN");
  $("#mqttStatus").removeClass().addClass("badge bg-secondary").text("CONNECTING");
});

function MQTTconnect() {
  var cid = (typeof clientIdPrefix !== "undefined" ? clientIdPrefix : "web_")
          + Math.random().toString(16).substr(2, 8);

  mqtt = new Paho.MQTT.Client(host, Number(port), path, cid);

  mqtt.onConnectionLost = onConnectionLost;
  mqtt.onMessageArrived = onMessageArrived;

  var options = {
    timeout: 8,
    useSSL: !!useTLS,
    cleanSession: !!cleansession,
    onSuccess: onConnect,
    onFailure: function (e) {
      console.log("MQTT failed:", e.errorMessage);
      $("#mqttStatus").removeClass().addClass("badge bg-danger").text("GAGAL");
      setTimeout(MQTTconnect, reconnectTimeout);
    }
  };

  if (username && username.length > 0) {
    options.userName = username;
    options.password = password;
  }

  try {
    mqtt.connect(options);
  } catch (err) {
    console.log("MQTT connect exception:", err);
    $("#mqttStatus").removeClass().addClass("badge bg-danger").text("ERROR");
    setTimeout(MQTTconnect, reconnectTimeout);
  }
}

function onConnect() {
  console.log("MQTT connected");
  $("#mqttStatus").removeClass().addClass("badge bg-success").text("TERHUBUNG");
  mqtt.subscribe(topic_sub);
}

function onConnectionLost(res) {
  console.log("MQTT lost:", res.errorMessage);
  $("#mqttStatus").removeClass().addClass("badge bg-warning text-dark").text("PUTUS");
  setTimeout(MQTTconnect, reconnectTimeout);
}

function setGateUI(open) {
  if (open) {
    $("#gateStatus").removeClass("bg-danger").addClass("bg-success").text("TERBUKA");
    $("#servo").text("90°");
    $("#ledGreen").text("ON");
    $("#ledRed").text("OFF");
  } else {
    $("#gateStatus").removeClass("bg-success").addClass("bg-danger").text("TERTUTUP");
    $("#servo").text("0°");
    $("#ledGreen").text("OFF");
    $("#ledRed").text("ON");
  }
}

function addHistory(uid, access) {
  historyNo++;
  var waktu = new Date().toLocaleString();

  var badge = (access === "GRANTED")
    ? '<span class="badge bg-success">GRANTED</span>'
    : '<span class="badge bg-danger">DENIED</span>';

  var nama = getNamaByUID(uid);

  $("#rfidHistory").prepend(`
    <tr>
      <td>${historyNo}</td>
      <td>
        <div class="fw-semibold">${nama}</div>
        <small class="text-muted">${uid}</small>
      </td>
      <td>${badge}</td>
      <td>${waktu}</td>
    </tr>
  `);
}

function onMessageArrived(message) {
  var t = message.destinationName;
  var p = (message.payloadString || "").trim();

  console.log("MQTT:", t, p);

  var T_STATUS   = topic_prefix + "/status";
  var T_LOCK     = topic_prefix + "/lock";
  var T_DISTANCE = topic_prefix + "/distance";
  var T_RFID     = topic_prefix + "/rfid";
  var T_ACCESS   = topic_prefix + "/access";

  if (t === T_STATUS) {
    if (p === "OPEN") setGateUI(true);
    if (p === "CLOSED") setGateUI(false);
  }

  if (t === T_LOCK) {
    if (p === "LOCKED") setLockUI(true);
    if (p === "UNLOCKED") setLockUI(false);
  }

  if (t === T_DISTANCE) {
    $("#distance").text(p);
  }

  if (t === T_RFID) {
    lastUID = p;
    var nama = getNamaByUID(p);
    $("#rfidStatus").text(nama + " (" + p + ")");
  }

  if (t === T_ACCESS) {
    if (p === "LOCK_ACTIVE") {
      $("#rfidStatus").text("LOCK aktif (akses ditolak)");
      return;
    }
    $("#rfidStatus").text("Access: " + p);

    if ((p === "GRANTED" || p === "DENIED") && lastUID !== "-") {
      addHistory(lastUID, p);
    }
  }
}

function sendmesg(topic, command) {
  if (!mqtt || !mqtt.isConnected()) return alert("MQTT belum terhubung");
  var msg = new Paho.MQTT.Message(command);
  msg.destinationName = topic;
  mqtt.send(msg);
}
