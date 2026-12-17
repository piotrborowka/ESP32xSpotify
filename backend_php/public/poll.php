<?php
require_once __DIR__ . '/../lib/common.php';

$deviceId = $_GET['device_id'] ?? '';

if (!validDeviceId($deviceId)) {
    jsonResponse(['error' => 'Missing or invalid device_id'], 400);
}

// Occasionally sweep pairings that were never picked up.
if (mt_rand(1, 50) === 1) {
    pruneOldFiles(TOKENS_DIR, '*.json', PAIRING_TTL);
}

$file = tokenFile($deviceId);
$content = @file_get_contents($file);

if ($content === false) {
    jsonResponse(['status' => 'waiting'], 202);
}

// One-shot hand-off: the device persists the token (and any rotated
// successor) itself, and refresh.php never reads this file.
@unlink($file);

$json = json_decode($content, true);

if (!is_array($json) || empty($json['refresh_token'])) {
    jsonResponse(['error' => 'Stored refresh token is missing or invalid'], 500);
}

if ((int)($json['created_at'] ?? 0) + PAIRING_TTL < time()) {
    // Expired: discarded above, so the user has to authorize again.
    jsonResponse(['status' => 'waiting'], 202);
}

jsonResponse(['refresh_token' => $json['refresh_token']]);
