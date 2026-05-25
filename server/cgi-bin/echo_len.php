<?php
// In CGI mode, php://stdin is NOT available — must use php://input
// Reference: https://www.php.net/manual/en/wrappers.php.php
$body = file_get_contents("php://input");
echo "RECEIVED_LEN=" . strlen($body) . "_END";
