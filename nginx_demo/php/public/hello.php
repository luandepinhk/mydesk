<?php
$name = isset($_GET['name']) ? $_GET['name'] : 'World';
echo "Hello, " . htmlspecialchars($name, ENT_QUOTES, 'UTF-8');
