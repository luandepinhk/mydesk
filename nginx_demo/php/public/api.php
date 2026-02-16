<?php
header('Content-Type: application/json');
echo json_encode([
    'status' => 'ok',
    'time' => date('c'),
    'php' => PHP_VERSION,
    'host' => gethostname()
]);
