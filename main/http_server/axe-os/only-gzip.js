const fs = require('fs');
const path = require('path');

const directory = './dist/axe-os';

function pruneDir(dir) {
    for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
        const filePath = path.join(dir, entry.name);
        if (entry.isDirectory()) {
            pruneDir(filePath);
        } else if (!entry.name.endsWith('.gz')) {
            // Only remove uncompressed file if its precompressed .gz sibling exists (or top-level non-gz)
            if (dir === directory || fs.existsSync(filePath + '.gz')) {
                fs.unlinkSync(filePath);
                console.log(`Removed file: ${filePath}`);
            }
        }
    }
}

pruneDir(directory);
