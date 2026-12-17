<?php
// Converts a Spotify album cover to raw RGB565 (little-endian) for the TFT.
require_once __DIR__ . '/../lib/common.php';

const MAX_IMAGE_BYTES = 2 * 1024 * 1024;
const CACHE_MAX_AGE   = 30 * 24 * 3600;

$url  = $_GET['url'] ?? '';
$size = isset($_GET['size']) ? max(64, min(200, (int)$_GET['size'])) : 140;

// Strict allow-list: only Spotify's image CDN (prevents SSRF).
if (!is_string($url) || !preg_match('#^https://i\.scdn\.co/image/[a-zA-Z0-9_-]+$#', $url)) {
    http_response_code(400);
    exit('Invalid image URL');
}

function sendCover(string $data): void
{
    header('Content-Type: application/octet-stream');
    header('Content-Length: ' . strlen($data));
    // Spotify image URLs are content-addressed, so the result never changes.
    header('Cache-Control: public, max-age=31536000, immutable');
    echo $data;
    exit;
}

$cacheFile = COVER_CACHE_DIR . '/' . md5($url . '_' . $size) . '.rgb565';

$cached = @file_get_contents($cacheFile);
if ($cached !== false && strlen($cached) === $size * $size * 2) {
    sendCover($cached);
}

// Fetch with timeouts and a size cap.
$ch = curl_init($url);
curl_setopt_array($ch, [
    CURLOPT_RETURNTRANSFER => true,
    CURLOPT_CONNECTTIMEOUT => 5,
    CURLOPT_TIMEOUT        => 10,
    CURLOPT_FOLLOWLOCATION => false,
    CURLOPT_NOPROGRESS     => false,
    CURLOPT_PROGRESSFUNCTION => function ($ch, $dlTotal, $dlNow) {
        return ($dlTotal > MAX_IMAGE_BYTES || $dlNow > MAX_IMAGE_BYTES) ? 1 : 0; // non-zero aborts
    },
]);
$jpegData = curl_exec($ch);
$httpCode = (int)curl_getinfo($ch, CURLINFO_HTTP_CODE);
curl_close($ch);

if ($jpegData === false || $httpCode !== 200) {
    http_response_code(502);
    exit('Failed to fetch cover');
}

$srcImg = @imagecreatefromstring($jpegData);
unset($jpegData);
if (!$srcImg) {
    http_response_code(502);
    exit('Invalid image data');
}

$dstImg = imagecreatetruecolor($size, $size);
imagecopyresampled($dstImg, $srcImg, 0, 0, 0, 0, $size, $size, imagesx($srcImg), imagesy($srcImg));
imagedestroy($srcImg);

$rows = [];
$row  = [];
for ($y = 0; $y < $size; $y++) {
    for ($x = 0; $x < $size; $x++) {
        $rgb = imagecolorat($dstImg, $x, $y);
        $row[$x] = (($rgb >> 8) & 0xF800) | (($rgb >> 5) & 0x07E0) | (($rgb >> 3) & 0x001F);
    }
    $rows[] = pack('v*', ...$row);
}
imagedestroy($dstImg);
$rawRgb565 = implode('', $rows);

// Occasionally prune old cache entries so the cache can't grow forever.
if (mt_rand(1, 100) === 1) {
    pruneOldFiles(COVER_CACHE_DIR, '*.rgb565', CACHE_MAX_AGE);
}
atomicWrite($cacheFile, $rawRgb565, 0600);

sendCover($rawRgb565);
