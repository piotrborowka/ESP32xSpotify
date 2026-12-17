<?php
require_once __DIR__ . '/../lib/common.php';

$deviceId = $_GET['device_id'] ?? '';

if (!validDeviceId($deviceId)) {
    http_response_code(400);
    exit('Error: Missing or invalid device_id. Scan the QR code again.');
}

$scopes = [
    'user-read-playback-state',
    'user-read-currently-playing',
    'user-read-playback-position',
    'user-modify-playback-state',
];

// The device ID travels through Spotify's auth flow as 'state'.
$authUrl = 'https://accounts.spotify.com/authorize?' . http_build_query([
    'response_type' => 'code',
    'client_id'     => SPOTIFY_CLIENT_ID,
    'scope'         => implode(' ', $scopes),
    'redirect_uri'  => REDIRECT_URI,
    'state'         => $deviceId,
    'show_dialog'   => 'true',
]);

// Ask the user to confirm the device ID first, so a link carrying someone
// else's device ID can't silently pair the user's account with that device.
header('Cache-Control: no-store');
header('X-Frame-Options: DENY');
?>
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Pair Spotify controller</title>
<style>
  body { font-family: system-ui, sans-serif; max-width: 26rem; margin: 3rem auto; padding: 0 1rem; text-align: center; }
  code { display: block; font-size: 1.6rem; letter-spacing: .08em; margin: 1rem 0; }
  a.btn { display: inline-block; padding: .8rem 1.6rem; border-radius: 2rem; background: #1db954; color: #fff; text-decoration: none; font-weight: 600; }
  p.note { color: #666; font-size: .9rem; }
</style>
</head>
<body>
  <h1>Pair Spotify controller</h1>
  <p>You are about to link your Spotify account to device:</p>
  <code><?= h($deviceId) ?></code>
  <p class="note">Check that this ID matches the one shown on your controller's screen.
     If it doesn't, close this page.</p>
  <p><a class="btn" href="<?= h($authUrl) ?>">Continue to Spotify</a></p>
</body>
</html>
