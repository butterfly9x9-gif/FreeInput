using System.IO;
using System.Security.Cryptography;
namespace Mapper.Frontend;
// A library deletion never follows document-supplied paths. Retain recoverable
// personal data in a non-enumerated directory; immutable running snapshots survive.
public static class ProfileDeletion {
 public static void Delete(string store,string path,string revision){
  var root=Path.GetFullPath(store);var file=Path.GetFullPath(path);
  if(Path.GetDirectoryName(file)!=root || Path.GetExtension(file)!=".json")throw new InvalidDataException("INVALID_PROFILE_PATH");
  var bytes=File.ReadAllBytes(file);
  if(Convert.ToHexString(SHA256.HashData(bytes))!=revision)throw new InvalidDataException("PROFILE_CONFLICT: 配置已变化，请刷新后再删除");
  var archive=Path.Combine(root,"Deleted");Directory.CreateDirectory(archive);
  File.Move(file,Path.Combine(archive,Path.GetFileNameWithoutExtension(file)+"-"+Guid.NewGuid().ToString("N")+".json"));
 }
}
