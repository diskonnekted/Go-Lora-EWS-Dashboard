<?php
// proxy.php - Simple PHP Proxy to bypass Apache mod_proxy issues
// Usage: http://yourdomain.com/proxy.php?path=/api/v1/latest

$backend = "http://127.0.0.1:3012";
$path = isset($_GET['path']) ? $_GET['path'] : '/';

// Handle Clean URLs via .htaccess (if path is passed via server var)
if (isset($_SERVER['PATH_INFO'])) {
    $path = $_SERVER['PATH_INFO'];
}

$url = $backend . $path;
$method = $_SERVER['REQUEST_METHOD'];

// Get Request Headers
$headers = getallheaders();
$request_headers = [];
foreach ($headers as $key => $value) {
    if ($key !== 'Host') {
        $request_headers[] = "$key: $value";
    }
}

// Init Curl
$ch = curl_init();
curl_setopt($ch, CURLOPT_URL, $url);
curl_setopt($ch, CURLOPT_CUSTOMREQUEST, $method);
curl_setopt($ch, CURLOPT_RETURNTRANSFER, true);
curl_setopt($ch, CURLOPT_HEADER, true); // Get response headers
curl_setopt($ch, CURLOPT_HTTPHEADER, $request_headers);

// Pass POST/PUT body
if ($method === 'POST' || $method === 'PUT') {
    $input = file_get_contents('php://input');
    curl_setopt($ch, CURLOPT_POSTFIELDS, $input);
}

// Execute
$response = curl_exec($ch);
$http_code = curl_getinfo($ch, CURLINFO_HTTP_CODE);
$header_size = curl_getinfo($ch, CURLINFO_HEADER_SIZE);
$response_headers = substr($response, 0, $header_size);
$body = substr($response, $header_size);

curl_close($ch);

// Pass Response Headers
$header_lines = explode("\r\n", $response_headers);
foreach ($header_lines as $header) {
    if (strlen($header) > 0) {
        header($header);
    }
}

// Output Body
echo $body;
?>