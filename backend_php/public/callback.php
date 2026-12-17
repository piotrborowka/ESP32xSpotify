<?php
require_once __DIR__ . '/../lib/common.php';

header('Cache-Control: no-store');

function page(string $title, string $message, int $status = 200): void
{
    http_response_code($status);
    echo '<!DOCTYPE html><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">';
    echo '<h1>' . $title . '</h1><p>' . $message . '</p>';
    exit;
}

if (isset($_GET['error'])) {
    page('Error 😞', 'Spotify Auth Error: ' . h($_GET['error']), 400);
}

$code     = $_GET['code'] ?? '';
$deviceId = $_GET['state'] ?? '';

if (!is_string($code) || $code === '' || !validDeviceId($deviceId)) {
    page('Error 😞', 'Invalid response from Spotify.', 400);
}

[$httpCode, $response] = spotifyTokenRequest([
    'grant_type'   => 'authorization_code',
    'code'         => $code,
    'redirect_uri' => REDIRECT_URI,
]);

$json = $httpCode === 200 ? json_decode($response, true) : null;

if (!is_array($json) || empty($json['refresh_token'])) {
    page('Error 😞', 'Could not exchange the authorization code for tokens. Please try again.', 502);
}

// Store only what poll.php hands to the device.
$record = json_encode([
    'refresh_token' => $json['refresh_token'],
    'created_at'    => time(),
]);

if (!atomicWrite(tokenFile($deviceId), $record, 0600)) {
    page('Error 😞', 'Could not save tokens for this device.', 500);
}

page('Success! 🎉', 'Device (' . h($deviceId) . ') authorized. Check your controller screen.');
