/* fs.c: SimpleFS file system */

#include "sfs/fs.h"
#include "sfs/logging.h"
#include "sfs/utils.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

/* External Functions */

/**
* Debug FileSystem by doing the following:
*
*  1. Read SuperBlock and report its information.
*
*  2. Read Inode Table and report information about each Inode.
*
* @param       disk        Pointer to Disk structure.
**/
void    fs_debug(Disk *disk) {
    Block block = {{0}};
    
    /* Read SuperBlock */
    if (disk_read(disk, 0, block.data) == DISK_FAILURE) {
        return;
    }
    
    printf("SuperBlock:\n");
    printf("    magic number is %s\n",
        (block.super.magic_number == MAGIC_NUMBER) ? "valid" : "invalid");
        printf("    %u blocks\n"         , block.super.blocks);
        printf("    %u inode blocks\n"   , block.super.inode_blocks);
        printf("    %u inodes\n"         , block.super.inodes);
        
        Block inode_block = {{0}};
        
        if (disk_read(disk, 1, inode_block.data) == DISK_FAILURE) { // now at the inode
            return;
        }
        /* Read Inodes */
        for(int i = 1; i <= block.super.inode_blocks; i++) {
            if (disk_read(disk, i, inode_block.data) == DISK_FAILURE) { // now at the inode
                return;
            }
            for (int k = 0; k < INODES_PER_BLOCK; k++) {
                Inode *inode = &inode_block.inodes[k]; // inode in inode block
                if (inode->valid == 0) continue;
                printf("Inode %d:\n", k); 
                printf("    size: %d bytes\n", inode->size);
                printf("    direct blocks:");
                for (int d = 0; d < POINTERS_PER_INODE; d++) {
                    if (inode->direct[d]) {
                        printf(" %d", inode->direct[d]);
                    }
                }
                printf("\n");
                
                if (inode->indirect == 0) {
                    continue;
                }
                
                Block indirect = {{0}};
                printf("    indirect block: %d\n", inode->indirect);  
                if (disk_read(disk, inode->indirect, indirect.data) == DISK_FAILURE) {
                    return;
                }
                printf("    indirect data blocks:");
                for (int j =0; j < POINTERS_PER_BLOCK; j++) {
                    if (indirect.pointers[j] != 0) {
                        printf(" %d", indirect.pointers[j]);  
                    }
                }
                printf("\n");
            }                
        }
        // indirect blocks
    }
    
    /**
    * Format Disk by doing the following:
    *
    *  1. Write SuperBlock (with appropriate magic number, number of blocks,
    *  number of inode blocks, and number of inodes).
    *
    *  2. Clear all remaining blocks.
    *
    * Note: Do not format a mounted Disk!
    *
    * @param       fs      Pointer to FileSystem structure.
    * @param       disk    Pointer to Disk structure.
    * @return      Whether or not all disk operations were successful.
    **/
    bool    fs_format(FileSystem *fs, Disk *disk) {
        if (fs == NULL || fs->disk != NULL || disk == NULL) return false;
        
        Block block = {{0}};
        block.super.magic_number = MAGIC_NUMBER;
        block.super.blocks = disk->blocks;
        block.super.inode_blocks = (disk->blocks+9)/10;
        block.super.inodes = block.super.inode_blocks*INODES_PER_BLOCK;
        if (disk_write(disk, 0, block.data) == DISK_FAILURE) return false; // writes to disk's superblock
        
        Block clean = {{0}};
        for (int i=1; i < disk->blocks; i++) {
            if (disk_write(disk, i, clean.data) == DISK_FAILURE) return false; // overwrite w 0s 
        }
        
        return true;
    }
    
    /**
    * Mount specified FileSystem to given Disk by doing the following:
    *
    *  1. Read and check SuperBlock (verify attributes).
    *
    *  2. Verify and record FileSystem disk attribute.
    *
    *  3. Copy SuperBlock to FileSystem meta data attribute
    *
    *  4. Initialize FileSystem free blocks bitmap.
    *
    * Note: Do not mount a Disk that has already been mounted!
    *
    * @param       fs      Pointer to FileSystem structure.
    * @param       disk    Pointer to Disk structure.
    * @return      Whether or not the mount operation was successful.
    **/
    bool    fs_mount(FileSystem *fs, Disk *disk) {
        if (fs == NULL || fs->disk != NULL || disk == NULL) return false;
        Block block = {{0}};
        if (disk_read(disk, 0, block.data) == DISK_FAILURE) return false; // superblock of the new disk
        if (block.super.magic_number != MAGIC_NUMBER || block.super.blocks != disk->blocks || block.super.inode_blocks != (disk->blocks + 9)/10 || block.super.inodes != block.super.inode_blocks * INODES_PER_BLOCK) return false;
        
        
        // free block
        bool *free_blocks = malloc(disk->blocks * sizeof(*free_blocks)); // allocate amount for each block. each stores bool.
        
        // initialize to true
        for (int i = 0; i < disk->blocks; i++) {
            free_blocks[i] = true;
        }
        
        free_blocks[0] = false; //superblock is always reserved
        
        for (int i = 1; i<=block.super.inode_blocks; i++) { // walk inode blocks
            free_blocks[i] = false;
            Block inode_block = {{0}};
            if (disk_read(disk, i, inode_block.data) == DISK_FAILURE) { // now at the inode
                free(free_blocks);
                return false;
            }
            for (int k = 0; k < INODES_PER_BLOCK; k++) {
                Inode *inode = &inode_block.inodes[k]; // inode in inode block
                if (inode->valid == 0) continue;
                for (int d = 0; d < POINTERS_PER_INODE; d++) {
                    if (inode->direct[d] != 0) { // if direct[d] has something
                        free_blocks[inode->direct[d]] = false; // occupied
                    }
                    if (inode->indirect != 0) { // if indirect is pointing at something
                        free_blocks[inode->indirect] = false; // occupied
                        Block indirect = {{0}};
                        if (disk_read(disk, inode->indirect, indirect.data) == DISK_FAILURE) {
                            free(free_blocks);
                            return false;
                        }
                        for (int j =0; j < POINTERS_PER_BLOCK; j++) {
                            if (indirect.pointers[j] != 0) {
                                free_blocks[indirect.pointers[j]] = false;
                            }
                        }
                    }   
                }
                
            }
        } 
        fs->disk = disk; // writes fs disk as new argument disk
        fs->meta_data = block.super; // SuperBlock meta_data = SuperBlock block.super
        fs->free_blocks = free_blocks;
        
        return true;
    }
    
    /**
    * Unmount FileSystem from internal Disk by doing the following:
    *
    *  1. Set FileSystem disk attribute.
    *
    *  2. Release free blocks bitmap.
    *
    * @param       fs      Pointer to FileSystem structure.
    **/
    void    fs_unmount(FileSystem *fs) {
        if (fs == NULL) {
            return;
        }
        
        free(fs->free_blocks);
        fs->free_blocks = NULL;
        fs->disk = NULL;
    }
    
    /**
    * Allocate an Inode in the FileSystem Inode table by doing the following:
    *
    *  1. Search Inode table for free inode.
    *
    *  2. Reserve free inode in Inode table.
    *
    * Note: Be sure to record updates to Inode table to Disk.
    *
    * @param       fs      Pointer to FileSystem structure.
    * @return      Inode number of allocated Inode.
    **/
    ssize_t fs_create(FileSystem *fs) {
        Block block = {{0}};
        if (disk_read(fs->disk,0,block.data)== DISK_FAILURE) { // superblock
            return -1;
        }
        
        for (int i=1; i <= block.super.inode_blocks; i++) { // inode blocks 
            Block inode_block = {{0}};
            // read next block (=inode block
            if (disk_read(fs->disk, i, inode_block.data) == DISK_FAILURE) {
                return -1;
            } 
            // read each inode in this inode block
            for (int k = 0; k<INODES_PER_BLOCK; k++) {
                Inode *inode = &inode_block.inodes[k];
                // find a free inode and reserve (setup)
                if (inode->valid == 0) {
                    inode->valid = 1;
                    inode->size = 0;
                    // write to disk, this specific i th block (update disk)
                    if (disk_write(fs->disk,i,inode_block.data) ==DISK_FAILURE) return -1;
                    return ((i-1)*INODES_PER_BLOCK)+k;
                }
            }
        }
        
        return -1;
    }
    
    /**
    * Remove Inode and associated data from FileSystem by doing the following:
    *
    *  1. Load and check status of Inode.
    *
    *  2. Release any direct blocks.
    *
    *  3. Release any indirect blocks.
    *
    *  4. Mark Inode as free in Inode table.
    *
    * @param       fs              Pointer to FileSystem structure.
    * @param       inode_number    Inode to remove.
    * @return      Whether or not removing the specified Inode was successful.
    **/
    bool    fs_remove(FileSystem *fs, size_t inode_number) {
        if (fs == NULL || fs->disk == NULL || inode_number >= fs->meta_data.inodes) return false;
        Block block = {{0}};
        if (disk_read(fs->disk,0,block.data)== DISK_FAILURE) { // superblock
            return -1;
        }
        
        // to locate to the correct inode_number
        size_t inode_number_block = inode_number/INODES_PER_BLOCK; // belongs to this block
        size_t inode_number_real = inode_number;
        if (inode_number > INODES_PER_BLOCK) inode_number_real = inode_number - INODES_PER_BLOCK;
        
        Block inode_block = {{0}};
        // read that block
        if (disk_read(fs->disk, 1+inode_number_block, inode_block.data) == DISK_FAILURE) {
            return -1;
        } 
        // find inode_number inode
        Inode *inode = &inode_block.inodes[inode_number_real];
        if (inode->valid == 0)  return false;
        
        // release
        for (int direct =0; direct < POINTERS_PER_INODE; direct++) {      
            fs->free_blocks[inode->direct[direct]] = true; 
            inode->direct[direct] = 0;
        }

        // if there's an indirect
        if (inode->indirect) {
            fs->free_blocks[inode->indirect] = true;
            Block indirect = {{0}};
            if (disk_read(fs->disk, inode->indirect, indirect.data) == DISK_FAILURE) return false;
            for (int j =0; j < POINTERS_PER_BLOCK; j++) {
                fs->free_blocks[indirect.pointers[j]] = true;
                inode->indirect = 0;
            }
        }
  
        inode->valid=false;
        inode->size=0;
        // write to disk
        if (disk_write(fs->disk, inode_number_block +1, inode_block.data) == DISK_FAILURE) return false;
        
        return true;
    }
    
    bool fs_load_inode (FileSystem *fs, size_t inode_number, Inode *node) {
        if (fs == NULL || fs->disk == NULL || node == NULL || inode_number >= fs->meta_data.inodes) return false;
        Block block = {{0}};
        if (disk_read(fs->disk,0,block.data)== DISK_FAILURE) { // superblock
            return -1;
        }
        
        // to locate to the correct inode_number
        size_t inode_number_block = inode_number/INODES_PER_BLOCK + 1; // belongs to this block
        size_t inode_number_real = inode_number;
        if (inode_number > INODES_PER_BLOCK) inode_number_real = inode_number - INODES_PER_BLOCK;
        
        Block inode_block = {{0}};
        // read that block
        if (disk_read(fs->disk, inode_number_block, inode_block.data) == DISK_FAILURE) {
            return -1;
        } 
        // find inode_number inode
        Inode *inode = &inode_block.inodes[inode_number_real];
        if (inode->valid == 0)  return false;
        *node = *inode;
        return true;
    }
    
    /**
    * Return size of specified Inode.
    *
    * @param       fs              Pointer to FileSystem structure.
    * @param       inode_number    Inode to remove.
    * @return      Size of specified Inode (-1 if does not exist).
    **/
    ssize_t fs_stat(FileSystem *fs, size_t inode_number) {
        Inode inode;
        if (fs_load_inode(fs, inode_number, &inode) == false) return -1;
        if (inode.size < 0) return -1;
        return inode.size;
    }
    
    /**
    * Read from the specified Inode into the data buffer exactly length bytes
    * beginning from the specified offset by doing the following:
    *
    *  1. Load Inode information.
    *
    *  2. Continuously read blocks and copy data to buffer.
    *
    *  Note: Data is read from direct blocks first, and then from indirect blocks.
    *
    * @param       fs              Pointer to FileSystem structure.
    * @param       inode_number    Inode to read data from.
    * @param       data            Buffer to copy data to.
    * @param       length          Number of bytes to read.
    * @param       offset          Byte offset from which to begin reading.
    * @return      Number of bytes read (-1 on error).
    **/
    ssize_t fs_read(FileSystem *fs, size_t inode_number, char *data, size_t length, size_t offset) {
        Inode inode;
        if (fs_load_inode(fs,inode_number, &inode)==false) return -1; // returns inode
        
        // turn byte into block (find logical block)
        size_t data_block = offset/BLOCK_SIZE;
        size_t data_offset = offset % BLOCK_SIZE;
        
        // based on the logical block, determine if direct/indirect
        // and get to the physical block
        Block physical_block = {{0}};
        
        // if direct
        if (offset >= inode.size) return 0;
        if (length > inode.size - offset) length = inode.size-offset;
        size_t accumulated = 0;
        size_t new_length = length;
        //read from the block starting direct block
        
        
        while (new_length > 0 && data_block < 5) {
            // read block
            if (inode.direct[data_block] == 0) return accumulated;
            if (disk_read(fs->disk, inode.direct[data_block], physical_block.data) == DISK_FAILURE) return -1;
            
            if (new_length > BLOCK_SIZE-data_offset) {         
                memcpy(data + accumulated, physical_block.data + data_offset, BLOCK_SIZE-data_offset);
                accumulated += BLOCK_SIZE;
                new_length -= (BLOCK_SIZE-data_offset);
                data_offset = 0;
            } else if (new_length<=BLOCK_SIZE) { // last piece
                memcpy(data+accumulated, physical_block.data, new_length);
                accumulated += new_length;
                new_length=0;
            }
            data_block++;
        } 
        if (new_length == 0) return accumulated;
        if (inode.indirect == 0) return accumulated;  
        
        // if indirect
        Block indirect_block = {{0}};
        if (disk_read(fs->disk, inode.indirect, indirect_block.data)==DISK_FAILURE) return false;
        size_t pointer = data_block-POINTERS_PER_INODE; // pointer starting point 
        
        while (new_length > 0 && pointer < POINTERS_PER_BLOCK) {
            // read from physical block 
            if (indirect_block.pointers[pointer] == 0) return accumulated; // reached the end
            if (disk_read(fs->disk, indirect_block.pointers[pointer], physical_block.data) == DISK_FAILURE) return -1;  
            
            if (new_length > BLOCK_SIZE-data_offset) {         
                memcpy(data + accumulated, physical_block.data + data_offset, BLOCK_SIZE-data_offset);
                accumulated += BLOCK_SIZE;
                new_length -= (BLOCK_SIZE-data_offset);
                data_offset = 0;
            } else if (new_length<=BLOCK_SIZE) { // last piece
                memcpy(data+accumulated, physical_block.data, new_length);
                accumulated += new_length;
                new_length=0;
            }
            pointer++;
        } 
        if (new_length ==0) return accumulated;
        
        return -1;
    }
    
    /**
    * Write to the specified Inode from the data buffer exactly length bytes
    * beginning from the specified offset by doing the following:
    *
    *  1. Load Inode information.
    *
    *  2. Continuously copy data from buffer to blocks.
    *
    *  Note: Data is read from direct blocks first, and then from indirect blocks.
    *
    * @param       fs              Pointer to FileSystem structure.
    * @param       inode_number    Inode to write data to.
    * @param       data            Buffer with data to copy
    * @param       length          Number of bytes to write.
    * @param       offset          Byte offset from which to begin writing.
    * @return      Number of bytes read (-1 on error).
    **/
    ssize_t fs_write(FileSystem *fs, size_t inode_number, char *data, size_t length, size_t offset) {
        Inode inode;

        // inode we want to look at
        if (fs_load_inode(fs,inode_number, &inode)==false) return -1;
        
        // find logical block
        // data_block is the block we will start writing. e.g. inode.direct[1]
        size_t data_block = offset/BLOCK_SIZE; 
        size_t data_offset = offset % BLOCK_SIZE;
        Block physical_block = {{0}}; 

        // check inode
        if (inode.valid == 0) return -1;
        
        // write to direct blocks first
        size_t accumulated = 0;
        size_t new_length = length;
        
        Block inode_block = {{0}};

        while (data_block<5 && new_length > 0) { 

            // allocate if direct block hasnt been allocated
            if (inode.direct[data_block] == 0) {
                // allocate a block and link direct <-> data block
                int i;
                for (i = fs->meta_data.inode_blocks+1; i < fs->meta_data.blocks; i++) {
                    
                    if (fs->free_blocks[i]) {
                        fs->free_blocks[i] = false;
                        inode.direct[data_block] = i;
                        Block block = {{0}};
                        if (disk_write(fs->disk, i, block.data)==DISK_FAILURE) return -1;
                        break;
                    }     
                }
                if (i == fs->meta_data.blocks) break; // full disk             
            }
            // if nothing is free, then end the while loop
            if (inode.direct[data_block] == 0) break;
          
            // jump to the direct[] to read from and save to inode_block
            if (disk_read(fs->disk, inode.direct[data_block],inode_block.data) == DISK_FAILURE) return -1;

            if (new_length > BLOCK_SIZE-data_offset) {       
                memcpy(inode_block.data + data_offset, data + accumulated, BLOCK_SIZE-data_offset);
                if (disk_write(fs->disk, inode.direct[data_block], inode_block.data) == DISK_FAILURE) return -1;
                accumulated     += BLOCK_SIZE - data_offset;
                new_length      -= (BLOCK_SIZE-data_offset);
                data_offset     = 0;
            } else if (new_length<=BLOCK_SIZE) { // last piece
                memcpy(inode_block.data + data_offset, data + accumulated, new_length);
                if (disk_write(fs->disk, inode.direct[data_block], inode_block.data) == DISK_FAILURE) return -1;
                accumulated += new_length;
                new_length=0;
            }
            // if we've reached the file size, then make inode invalid
            if (offset+accumulated == inode.size) inode.valid = 0;
            data_block++;
        } 
        // update inode size to disk (update union block's inodes block)
        if (offset + accumulated > inode.size) inode.size = offset + accumulated;
        Block inodes_block = {{0}};
        // which inode
        size_t inode_block_inode_number = inode_number/INODES_PER_BLOCK + 1;
        if (disk_read(fs->disk, inode_block_inode_number ,inodes_block.data)==DISK_FAILURE) return -1;
        inodes_block.inodes[inode_number%INODES_PER_BLOCK] = inode;
        if (disk_write(fs->disk, inode_block_inode_number ,inodes_block.data)==DISK_FAILURE) return -1;
        
        if (new_length == 0) return accumulated;

        // if we have less blocks left than pointer nodes (1024) to be allocated,
        //  we have to return because we can't make an indirect block
        if (data_block < POINTERS_PER_INODE) return accumulated;
        
        // if we need to write to an indirect block
        Block indirect_block = {{0}};

        // allocate an indirect block (block with 1024 pointers) if this inode doesnt have one
        if (inode.indirect == 0) {
            int i;
            for (i = fs->meta_data.inode_blocks+1; i < fs->meta_data.blocks; i++) {
                if (fs->free_blocks[i]) {
                    fs->free_blocks[i] = false;
                    inode.indirect = i;
                    Block block = {{0}};
                    if (disk_write(fs->disk, i, block.data)==DISK_FAILURE) return -1;
                    break;
                }
            }
            if (i == fs->meta_data.blocks) return accumulated; // full disk
        } else { // if it has one, jump to where the indirect block is
            if (disk_read(fs->disk, inode.indirect, indirect_block.data)==DISK_FAILURE) return -1;
        }
        
        // pointer number starting point 
        size_t pointer = data_block-POINTERS_PER_INODE; 
        while (new_length > 0 && pointer < POINTERS_PER_BLOCK) { 
            // allocate data block of this pointer block
            if (indirect_block.pointers[pointer] == 0) {
                int i;
                for (i = fs->meta_data.inode_blocks+1; i < fs->meta_data.blocks; i++) {   
                    if (fs->free_blocks[i]) {
                        fs->free_blocks[i] = false;
                        indirect_block.pointers[pointer] = i;
                        if (disk_write(fs->disk, inode.indirect, indirect_block.data) == DISK_FAILURE) return -1;
                        Block pointer_block = {{0}};
                        if (disk_write(fs->disk, i, pointer_block.data)==DISK_FAILURE) return -1;
                        break;
                    }
                }
                if (i == fs->meta_data.blocks) break; // full disk 
            }
            
            // jump to the data block that pointer is pointing to. save it into physical block
            if (disk_read(fs->disk, indirect_block.pointers[pointer], physical_block.data) == DISK_FAILURE) return -1;  
            
            if (new_length > BLOCK_SIZE-data_offset) {         
                memcpy(physical_block.data + data_offset, data + accumulated, BLOCK_SIZE-data_offset);
                if (disk_write(fs->disk, indirect_block.pointers[pointer], physical_block.data) == DISK_FAILURE) return -1;
                accumulated += BLOCK_SIZE - data_offset;
                new_length -= (BLOCK_SIZE-data_offset);
                data_offset = 0;

            } else if (new_length<=BLOCK_SIZE) { // last piece
                memcpy(physical_block.data + data_offset, data + accumulated, new_length);
                if (disk_write(fs->disk, indirect_block.pointers[pointer], physical_block.data) == DISK_FAILURE) return -1;
                accumulated += new_length;   
                new_length=0;
            }
            // if we've reached the file size, then make inode invalid
            if (offset+accumulated == inode.size) inode.valid = 0;
            pointer++;
        } 
        if (offset + accumulated > inode.size) inode.size = offset + accumulated;
        inode_block_inode_number = inode_number/INODES_PER_BLOCK + 1;
        if (disk_read(fs->disk, inode_block_inode_number ,inodes_block.data)==DISK_FAILURE) return -1;
        inodes_block.inodes[inode_number%INODES_PER_BLOCK] = inode;
        if (disk_write(fs->disk, inode_block_inode_number ,inodes_block.data)==DISK_FAILURE) return -1;
        return accumulated;
    }
    
    /* vim: set expandtab sts=4 sw=4 ts=8 ft=c: */
    