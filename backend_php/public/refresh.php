<?php
require_once __DIR__ . '/../lib/common.php';

if (($_SERVER['REQUEST_METHOD'] ?? '') !== 'POST') {
    header('Allow: POST');
    jsonResponse(['error' => 'Method not allowed'], 405);
}

// Accept form-encoded or JSON body.
$refreshToken = $_POST['refresh_token'] ?? '';
if ($refreshToken === '') {
    $input = json_decode(file_get_contents('php://input'), true);
    $refreshToken = is_array($input) ? ($input['refresh_token'] ?? '') : '';
}

if (!is_string($refreshToken) || $refreshToken === '') {
    jsonResponse(['error' => 'No refresh_token provided'], 400);
}

[$httpCode, $response] = spotifyTokenRequest([
    'grant_type'    => 'refresh_token',
    'refresh_token' => $refreshToken,
]);

if ($httpCode === 0) {
    jsonResponse(['error' => 'Spotify token endpoint unreachable'], 502);
}

// Relay Spotify's response as-is: the device relies on 'invalid_grant'
// to detect a revoked token and re-pair.
http_response_code($httpCode);
header('Content-Type: application/json; charset=utf-8');
header('Cache-Control: no-store');
echo $response;
