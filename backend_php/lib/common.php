<?php
// Shared helpers for the relay. Lives outside the web root (/var/www/lib).
require_once __DIR__ . '/../config.php';

// Private runtime data, outside the web root (/var/www/data).
define('DATA_DIR', __DIR__ . '/../data');
define('TOKENS_DIR', DATA_DIR . '/tokens');
define('COVER_CACHE_DIR', DATA_DIR . '/cover_cache');

// Unclaimed pairing tokens are discarded after this many seconds.
define('PAIRING_TTL', 600);

function jsonResponse($data, int $statusCode = 200): void
{
    http_response_code($statusCode);
    header('Content-Type: application/json; charset=utf-8');
    header('Cache-Control: no-store');
    echo json_encode($data);
    exit;
}

function h($s): string
{
    return htmlspecialchars((string)$s, ENT_QUOTES, 'UTF-8');
}

function validDeviceId($id): bool
{
    return is_string($id) && preg_match('/^[A-Za-z0-9_-]{8,64}$/', $id) === 1;
}

function ensureDir(string $dir): bool
{
    return is_dir($dir) || @mkdir($dir, 0700, true) || is_dir($dir);
}

function tokenFile(string $deviceId): string
{
    return TOKENS_DIR . '/' . $deviceId . '.json';
}

// Write to a temp file in the same directory, then rename, so readers never
// see a partially written file.
function atomicWrite(string $path, string $data, int $mode = 0600): bool
{
    $dir = dirname($path);
    if (!ensureDir($dir)) {
        return false;
    }
    // Same-directory temp name (tempnam() silently falls back to /tmp).
    // The .tmp suffix keeps it out of the pruning globs.
    $tmp = $path . '.' . bin2hex(random_bytes(6)) . '.tmp';
    if (@file_put_contents($tmp, $data) !== strlen($data) || !@chmod($tmp, $mode) || !@rename($tmp, $path)) {
        @unlink($tmp);
        return false;
    }
    return true;
}

// Delete files in $dir matching $pattern older than $maxAge seconds.
function pruneOldFiles(string $dir, string $pattern, int $maxAge): void
{
    $cutoff = time() - $maxAge;
    foreach (glob($dir . '/' . $pattern, GLOB_NOSORT) ?: [] as $f) {
        $mtime = @filemtime($f);
        if ($mtime !== false && $mtime < $cutoff) {
            @unlink($f);
        }
    }
}

// POST to Spotify's token endpoint with client credentials.
// Returns [httpCode, body]; httpCode is 0 if the request failed.
function spotifyTokenRequest(array $fields): array
{
    $ch = curl_init('https://accounts.spotify.com/api/token');
    curl_setopt_array($ch, [
        CURLOPT_POST           => true,
        CURLOPT_POSTFIELDS     => http_build_query($fields),
        CURLOPT_RETURNTRANSFER => true,
        CURLOPT_CONNECTTIMEOUT => 5,
        CURLOPT_TIMEOUT        => 10,
        CURLOPT_HTTPHEADER     => [
            'Authorization: Basic ' . base64_encode(SPOTIFY_CLIENT_ID . ':' . SPOTIFY_CLIENT_SECRET),
        ],
    ]);
    $body = curl_exec($ch);
    $code = (int)curl_getinfo($ch, CURLINFO_HTTP_CODE);
    curl_close($ch);

    if ($body === false) {
        return [0, null];
    }
    return [$code, $body];
}
