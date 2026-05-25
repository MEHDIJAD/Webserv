<?php
if ($_SERVER["REQUEST_METHOD"] !== "POST") { echo "wrong method"; exit(0); }
if (!isset($_FILES["file"]) || $_FILES["file"]["error"] !== 0) { echo "no file"; exit(0); }
$name = basename($_FILES["file"]["name"]);
$dest = __DIR__ . "/../www/upload/" . $name;
if (copy($_FILES["file"]["tmp_name"], $dest)) { echo "Uploaded: " . $name; } else { echo "Failed"; }
